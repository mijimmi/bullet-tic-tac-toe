# Who does what

Put your name next to a track and open a draft PR early. Every track can be built and tested on its own (use `nc` in place of a client; see the README).

| # | Track | Files | Owner |
|---|---|---|---|
| 1 | **Server + matchmaking** | `server/src/server.c`, `server/src/discovery.c`, `server/src/matchmaker.c`, `common/src/protocol.c` | Christian |
| 2 | **Move validation + game rules** | `common/src/board.c`, `ttt_round_move()` in `common/src/round.c` | _name_ |
| 3 | **Client stats + rating** (W/L/D, win streak, best streak) | `server/src/players.c`, `common/src/rating.c`, `STATS` command | _name_ |
| 4 | **Chess-style round timers** | clocks in `common/src/round.c`, match state in `server/src/match.c`, `select()` timeout, TIMEOUT/FORFEIT results, ready and rematch deadlines | _name_ |
| 5 | **Client networking** | `client/src/net/net_client.c` (discovery, non-blocking connect, line buffering) | Warren |
| 6 | **Frontend + assets** | `client/src/main.c`, `client/src/scenes/`, `client/src/gfx/`, everything in `assets/` | Jimmy |

### Notes per track

1. **Server + matchmaking.** This is the backbone; tracks 2 to 4 plug into it. Do the `select()` loop, accept/disconnect, per-client line buffers, the state machine and dispatch, the discovery responder, and the rating-window queue. Build the loop first so others can test against it.
2. **Move validation.** These rules can run on the frontend for instant feedback, but sir expects **the server** to validate moves, so the server must reject illegal moves too. Write the rules once in `common/src/board.c` and both sides call them. Pure functions, easy to unit test, so add tests in `tests/test_main.c`.
3. **Stats.** Elo update after each game, wins/losses/draws, streaks, and saving/loading `stats.txt`. Send the numbers in `200 WELCOME`, `240 RESULT` and `250 STATS`.
4. **Timers.** Decided: 5 s chess clock per player per round, nothing added back (PROTOCOL.md §3). `common/src/round.c` already has the clock logic (`ttt_round_*`, tested). A player who goes idle must still lose on time, so the `select()` timeout has to account for the clocks. Plus the ready and rematch windows (PROTOCOL.md, "Rounds and rematches").
5. **Client networking.** A UDP broadcast with retries, then non-blocking TCP. `net_client_poll()` returns one parsed line at a time. Never include `raylib.h` in this file.
6. **Frontend.** Scenes (LOGIN → QUEUE → MATCH FOUND → GAME → QUEUE ...; the game screen also shows the round result and the rematch choice), a local clock countdown, the rating ±delta on the result screen. Uses only `net_client.h`.

## Milestones

| | Goal | Done when |
|---|---|---|
| M1 | Protocol frozen | Everyone has read PROTOCOL.md and agrees; open questions settled |
| M2 | Server talks | `nc` can LOGIN, JOIN and get `210 QUEUED` |
| M3 | Discovery | Client finds the server on the same Wi-Fi/hotspot without an IP |
| M4 | A full game | Two clients play to WIN/LOSS/DRAW, and the server rejects bad moves |
| M5 | Bullet mode | Clocks, TIMEOUT, FORFEIT, rematch flow, rating and W-L-D |
| M6 | Polish | Final assets, sounds, result screen, demo on several laptops |
