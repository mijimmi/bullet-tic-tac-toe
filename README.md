# Bullet Tic-Tac-Toe

A networked tic-tac-toe game in C. The server matchmakes and referees, and the clients use a raylib GUI. Games are fast (about 6 seconds on each player's clock), and when a game ends the server queues your next one right away, so games keep coming.

> **Status:** project setup only. The modules exist with TODO stubs; no game logic yet.
> Start with [docs/TEAM.md](docs/TEAM.md) to find your part.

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
- **Stats:** the server tracks an Elo rating, wins, losses, draws and win streak for each nickname.

Details: [docs/PROTOCOL.md](docs/PROTOCOL.md) (wire format) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (modules, loops, rating).

## Repo layout

```
Every module keeps headers in include/ and sources in src/.

common/              shared by server + client (no raylib here)
  include/  src/
    protocol         ports, commands, reply codes, line parsing
    net              sockets that work on macOS, Linux and Windows
    board            tic-tac-toe rules (used to validate moves)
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
    scenes/          one screen each: title (name + Play), intro (X slash, O smash)
    gfx/             backdrop, lightning, fx (pixel-effect helpers)
    net/             net_client: discovery + non-blocking TCP (no raylib here)
assets/              art, UI, fonts, sounds, music (see assets/README.md)
tests/               unit tests (ctest)
tools/               asset scripts (make_tock_smash.py bakes the smashed TOCK)
docs/                protocol, architecture, team split
```

## Building

You need a C compiler and **CMake 3.16+**. The first client build downloads and compiles raylib 5.5 (about a minute). If raylib is already installed, CMake uses that copy instead.

| OS | Install |
|---|---|
| macOS | `xcode-select --install` and `brew install cmake` |
| Ubuntu/Debian | `sudo apt install build-essential cmake libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev` |
| Windows | Visual Studio 2022 with "Desktop development with C++" (it includes CMake). Use the *x64 Native Tools* prompt. |

```bash
cmake -S . -B build
cmake --build build
```

Executables end up in `build/server/` and `build/client/` (on Windows with Visual Studio, inside a `Debug/` subfolder).

```bash
./build/server/ttt_server            # start the server
./build/client/ttt_client            # start a client (run several to test)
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

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md). Short version: branch off `main`, open a pull request, CI must pass, and one teammate reviews.
