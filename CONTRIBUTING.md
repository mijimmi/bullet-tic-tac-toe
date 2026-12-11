# Contributing

## Workflow

1. Pull the latest `main`, then branch: `git checkout -b server/select-loop` (prefix with your track: `server/`, `rules/`, `stats/`, `timer/`, `net/`, `ui/`, `assets/`, `docs/`).
2. Commit small, working steps. Message style: `server: accept connections and buffer lines`.
3. Push and open a pull request into `main`. Draft PRs are welcome early.
4. CI (GitHub Actions) builds on macOS, Linux and Windows and runs the tests. It has to pass.
5. One teammate reviews, then merge. Nobody pushes straight to `main`.

## Rules that keep us from breaking each other

- **The protocol is a contract.** If you change `common/include/protocol.h`, update `docs/PROTOCOL.md` in the same PR and tell the group chat.
- **Never put `raylib.h` and `net.h` in the same file** (Windows won't compile it; see docs/ARCHITECTURE.md).
- `common/` must not depend on raylib; the server builds without it.
- **Headers go in `include/`, sources in `src/`.** In the client, put both halves in the same group (`scenes/`, `gfx/` or `net/`), include them as `"gfx/backdrop.h"`, and add the `.c` to `client/CMakeLists.txt`.
- The server is single-threaded. Don't add threads or blocking calls (`sleep`, blocking `recv`) to it.
- Fix compiler warnings in your own code before opening a PR.
- Run `clang-format -i <file>` before committing if you have it (the config is `.clang-format`).

## Building and testing

```bash
cmake -S . -B build && cmake --build build
ctest --test-dir build --output-on-failure
```

When you finish a pure function (board rules, rating, parsing), add a test in `tests/test_main.c`.
