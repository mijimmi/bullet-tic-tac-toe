# Architecture

## Server: one thread, one `select()`

The server runs on a single thread. `select()` waits on every socket at once, so many matches run side by side without threads or locks.

```
loop:
    timeout = time until the nearest game clock runs out (or the next ready or rematch deadline)
    select(listen_sock, discovery_sock, every client sock, timeout)

    listen_sock readable     -> accept(), new client in state CONNECTED
    discovery_sock readable  -> discovery_handle(): reply "SERVER TTT/1 ..."
    client sock readable     -> recv() into that client's buffer
                                for each complete line: dispatch(client, line)
                                recv() == 0  -> disconnect (forfeit if IN_GAME)

    for each match:  tick_matches(now) -> TIMEOUT? send RESULT, update stats
    matchmaker_tick(now)              -> pair players, send 220 MATCH
    ready or rematch deadline passed -> call off the match / send 210 QUEUED or 211 LEFT_QUEUE
```

Each client struct holds: socket, state (`ttt_conn_state`), nickname, a pointer to its `player_stats`, an input buffer for partial lines, the current match id, and the deadline for its next ready or rematch answer.

`dispatch()` checks things in this order: syntax, then logged in, then state, then command-specific rules. It always answers with exactly one reply line, plus any events.

## Who validates moves?

**The server always does.** The client can check moves too, for instant feedback (graying out taken cells, for example), but the server's verdict is final. Both sides call the same functions in `common/src/board.c`, so the rules are written once.

## Bullet clock

The board and clocks live in `common/src/round.c` (`ttt_round_*`). `server/src/match.c` keeps a `ttt_round` inside the match, and `server/src/server.c` drives it:

- On each move: `ttt_round_move()` charges the mover's clock first. If that is ≤ 0, the mover lost on time (even if the move was legal). Otherwise it applies the move and starts the opponent's clock.
- `ttt_round_ms_until_timeout()` feeds the `select()` timeout. Without it, a player who simply stops moving would never lose on time.
- `230 BOARD` carries both clocks so the client can count down on screen.

## Matchmaking and rating

**Rating:** Elo (`common/src/rating.c`). New players start at 1200 with K = 32.

```
expected_a = 1 / (1 + 10^((rb - ra) / 400))
ra' = ra + K * (score_a - expected_a)        score: win 1, draw 0.5, loss 0
```

**Pairing** (`server/src/matchmaker.c`): go through the queue oldest-first. A player who has waited `t` seconds accepts an opponent within `100 + 50*t` rating points. Pair them with the closest-rated player inside that window. Choose X and O at random. A small playtest group still gets paired within a few seconds, and in a big lobby similar ratings meet. Two players whose match just ended (`LEAVE` or the rematch window running out) skip each other for `MM_AVOID_MS` (10 s), so FIND NEW FOE pairs you with someone else when anyone else is waiting.

**Stats** (`server/src/players.c`): rating, wins, losses, draws, current win streak (reset on a loss or draw) and best streak. They are saved to `stats.txt` after every game and loaded at startup.

## Client: one frame at a time, never blocking

```
every frame (60 fps):
    while net_client_poll() returns a line: update state / switch scene
    update scene (input: typing nickname, clicking cells)
    draw scene (board, clocks counting down, results)
```

The socket is non-blocking, and `connect()` is non-blocking too, so the window never freezes.

### Important: raylib and Winsock don't mix

On Windows, `<winsock2.h>` (pulled in by `common/include/net.h`) and `raylib.h` both define names like `Rectangle`, `CloseWindow` and `DrawText`. A file that includes both will not compile. The rule:

- `client/src/main.c` and the other UI files include `raylib.h` and `net/net_client.h`. They **never** include `net.h`.
- `client/src/net/net_client.c` includes `net.h`. It **never** includes `raylib.h`.
- `net_client.h` uses an opaque struct, so no socket types leak into UI code.

## Scenes (client)

| Scene | Shows | Leaves on |
|---|---|---|
| LOGIN | nickname box, "Find Match" button, "searching for server..." | `200 WELCOME` + `210 QUEUED` → QUEUE |
| QUEUE | "Finding opponent...", your rating | `220 MATCH` → GAME |
| MATCH | both players, coin flip, READY ("ROUND N" on rematches) | `230 BOARD` → GAME |
| GAME | board, both clocks, names, ratings, W-L-D, match score; after `240 RESULT` the round's result with REMATCH / FIND NEW FOE | `220 MATCH` → MATCH (rematch), `210 QUEUED` → QUEUE |

Run `ttt_client --local` to play the whole flow alone: `client/src/net/local_server.c` answers the client's lines the way the server would.
