# Bullet Tic-Tac-Toe

A networked tic-tac-toe game in C. The server matchmakes and referees, and the clients use a raylib GUI. Rounds are fast (5 seconds on each player's clock), and a match against the same opponent runs up to 5 rounds, first to 3 wins, with a rematch choice after each round.

> **Status:** the game rules, bullet clock, match/rematch rules, rating maths, the protocol and the whole game screen are done and tested. You can play it today with `ttt_client --local` (no server needed). **Not written yet:** the server (`server/`) and the client's network code (`client/src/net/net_client.c`), which are still TODO stubs.
> Start with [docs/TEAM.md](docs/TEAM.md) to find your part, and [Handover for the server and networking team](#handover-for-the-server-and-networking-team) below.

## How it works

```
 ┌──────────┐  1. UDP broadcast "DISCOVER TTT/1"        ┌──────────────┐
 │  client  │ ────────────────────────────────────────▶ │              │
 │ (raylib) │ ◀──────────────────────────────────────── │    server    │
 └──────────┘  2. "SERVER TTT/1 45455 <name>"           │ matchmaker + │
      │                                                 │   referee    │
      └──── 3. TCP: LOGIN / JOIN / MOVE ... ──────────▶ │  (select())  │
           ◀─── MATCH / BOARD / RESULT / QUEUED ─────── └──────────────┘
```

- **Discovery:** the client finds the server by itself (UDP broadcast), so nobody types an IP address.
- **Matchmaking:** players with close ratings are paired first. The allowed rating gap grows the longer someone waits.
- **Referee:** the server validates every move and runs both chess-style clocks. If your clock runs out you lose; if you disconnect you forfeit.
- **Matches:** up to 5 rounds against the same opponent, first to 3 wins. After every round both players choose REMATCH or FIND NEW FOE (10 s). Sides are decided by a coin flip each round.
- **Stats:** Elo rating (start 1200, K=32) plus wins, losses, draws and win streaks, updated after every round. The server saves them to `stats.txt` after every round and loads them at startup, so they survive a restart.

Details: [docs/PROTOCOL.md](docs/PROTOCOL.md) (wire format) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (modules, loops, rating).

## Repo layout

```
Every module keeps headers in include/ and sources in src/.

common/              shared by server + client (no raylib here)
  include/  src/
    protocol         ports, commands, reply codes, line parsing
    net              sockets that work on macOS, Linux and Windows
    board            tic-tac-toe rules (used to validate moves)
    round            one round: board + both player clocks, who won and why
    set              one match: score over up to 5 rounds, first to 3
    rating           Elo rating
server/              ttt_server
  include/  src/
    main.c           command-line flags
    server           select() loop, connections, command dispatch
    discovery        UDP discovery responder
    matchmaker       rating-based queue
    match            one game: board + bullet clocks
    players          stats store (rating, W/L/D, streaks) + save file
client/              ttt_client
  src/main.c         window, scene switching, input
  include/  src/     grouped the same way on both sides:
    scenes/          one screen each: intro, title, settings, credits, queue, match found, game
    gfx/             backdrop, lightning, fx, pieces (board + X/O art, placeholders)
    audio/           sfx: sound effects and how loud each one plays; music: menu, queue and match music
    net/             net_client: discovery + non-blocking TCP (no raylib here)
                     local_server: a fake server for --local (no raylib here)
assets/              art, UI, fonts, sounds, music (see assets/README.md)
tests/               unit tests (ctest)
tools/               asset scripts (make_tock_smash.py bakes the smashed TOCK,
                     level_sfx.py trims and levels sound effects,
                     make_icon.py packs the game icon)
docs/                protocol, architecture, team split
```

## Building

You need a C compiler and **CMake 3.16+**. The first client build downloads and compiles raylib 5.5 (about a minute). If raylib is already installed, CMake uses that copy instead.

| OS | Install |
|---|---|
| macOS | `xcode-select --install` and `brew install cmake` |
| Ubuntu/Debian | `sudo apt install build-essential cmake libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev` |
| Windows | Visual Studio 2022 (or just the Build Tools) with "Desktop development with C++" (it includes CMake). Use the *x64 Native Tools* prompt, then add `-C Debug` to `ctest`. Alternative: MSYS2 UCRT64 with `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja git`, then `cmake -S . -B build -G Ninja`. |

```bash
cmake -S . -B build
cmake --build build
```

Executables end up in `build/server/` and `build/client/` (on Windows with Visual Studio, inside a `Debug/` subfolder).

```bash
./build/server/ttt_server            # start the server
./build/client/ttt_client            # start a client (run several to test)
./build/client/ttt_client --local    # no server: play both sides against "Rival"
ctest --test-dir build --output-on-failure
```

Working only on the server? Skip raylib:

```bash
cmake -S . -B build -DTTT_BUILD_CLIENT=OFF
```

### Testing the server without the client

The protocol is plain text, so `nc` (netcat) can stand in for a client:

```bash
nc localhost 45455                                    # then type: LOGIN alice
echo "DISCOVER TTT/1" | nc -u -w1 127.0.0.1 45454     # test discovery
```

## Handover for the server and networking team

Everything the server needs to referee a game already exists as plain C in `common/`. You don't have to re-implement any rules.

| You need to... | Use | Where |
|---|---|---|
| Check a move, find a win or draw | `ttt_board_*` | `common/include/board.h` |
| Run one round: board, both clocks, timeout, forfeit | `ttt_round_*` (`ttt_round_move`, `ttt_round_tick`, `ttt_round_ms_until_timeout` for the `select()` timeout) | `common/include/round.h` |
| Track the match score, 5 rounds / first to 3 | `ttt_set_*` | `common/include/set.h` |
| Update ratings after each round | `ttt_rating_*` | `common/include/rating.h` |
| Constants (5 s clock, 10 s ready and rematch windows) | `TTT_CLOCK_MS`, `TTT_READY_MS`, `TTT_REMATCH_MS`... | `common/include/protocol.h` |

A working example of a server's state machine is `client/src/net/local_server.c`. It speaks the real protocol (login, queue, match, ready, moves, results, rematch, leave, stats) for a single player against "Rival", and `tests/test_main.c` drives it through full matches. Copy its logic into `server/` and extend it from one match to many (a `select()` loop, one state per connection). The protocol is in [docs/PROTOCOL.md](docs/PROTOCOL.md).

Things the server has to get right:

- **Server's clock is the truth.** Send both clocks in every `230 BOARD`; the client only counts down for show. Use `ttt_round_ms_until_timeout` so an idle player still loses on time.
- **Each round has its own state.** After `240 RESULT` and `231 SET`, wait for `REMATCH` / `LEAVE` from both players. There is no automatic re-queue. See "Rounds and rematches" in the protocol doc for what happens on each timeout.
- **Disconnects.** A player who drops mid-round forfeits the round, and the match ends. The opponent gets `240 RESULT WIN FORFEIT`, `231 SET`, then `210 QUEUED` (see PROTOCOL.md, "Rounds and rematches").
- **Stats are saved after every round.** Rating, W-L-D and streaks are kept per nickname and updated after every round, draws and forfeits included. They're written to `stats.txt` (or `--stats FILE`; `--stats ""` keeps them in memory only) and loaded at startup. If the file can't be opened or read, or holds more players than the server can track (1024), the server keeps stats in memory for that run. Lines it can't parse are skipped and dropped on the next save.
- **Test without the client.** `nc localhost 45455` works for every command. See above.
- **Don't include `raylib.h` and `net.h` in one file.** Winsock and raylib clash on Windows.

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md). Short version: branch off `main`, open a pull request, CI must pass, and one teammate reviews.
