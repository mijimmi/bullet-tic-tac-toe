# Protocol: TTT/1

This is the contract between server and client. `common/include/protocol.h` holds the same constants in C. **If you change one, change the other in the same PR and tell the group.**

## 1. Discovery (UDP)

| | |
|---|---|
| Port | `45454` (`TTT_DISCOVERY_PORT`) |
| Client sends | `DISCOVER TTT/1` to broadcast `255.255.255.255:45454` |
| Server replies | `SERVER TTT/1 <tcp_port> <server_name>`, unicast to the sender |

- The client gets the server's IP from the **source address** of the reply, so the server never needs to know its own IP.
- The client re-sends every 500 ms until it gets a reply or 5 s pass. Then it shows "No server found".
- Some networks (campus Wi-Fi, for example) block broadcast. Fallback: `ttt_client --server HOST:PORT`.

## 2. Game connection (TCP)

- Default port `45455` (`TTT_DEFAULT_TCP_PORT`).
- ASCII text, one message per line, ending in `\n` (accept `\r\n` too). Max 256 bytes per line.
- Client → server: `COMMAND [arg]`. Commands are uppercase and case-sensitive.
- Server → client: `<code> <KEYWORD> [fields...]`, with fields separated by single spaces.
- Codes: `2xx` = OK or event, `4xx` = the client did something wrong, `5xx` = server fault.

### Connection states (tracked by the server)

```
CONNECTED --LOGIN--> LOBBY --JOIN--> WAITING --paired--> MATCHED --both READY--> IN_GAME
                       ^               ^  |                 |                       |
                       |               |  +--LEAVE--> LOBBY |                       |
                       |               +--foe not ready-----+                       |
                       +------------------you not ready-----+                       |
                                       +-----------------game over------------------+   (auto re-queue)
```

The server rejects a command sent in the wrong state with `403 WRONG_STATE`.

### Client → server commands

| Command | Allowed in | Success reply |
|---|---|---|
| `LOGIN <nick>` | CONNECTED | `200 WELCOME <nick> <rating> <w> <l> <d> <streak> <best_streak>` |
| `JOIN` | LOBBY | `210 QUEUED` |
| `LEAVE` | WAITING, or IN_GAME (applies after this game) | `211 LEFT_QUEUE` |
| `READY` | MATCHED | none to you; your opponent gets `222 OPP_READY` |
| `MOVE <cell>` | IN_GAME, your turn | `230 BOARD ...` sent to **both** players |
| `STATS [nick]` | any, after LOGIN | `250 STATS <nick> <rating> <w> <l> <d> <streak> <best_streak>` |
| `PING` | any | `201 PONG` |
| `QUIT` | any | `221 BYE`, then the server closes the connection |

Nickname: 1 to 16 characters from `A-Z a-z 0-9 _ -`. The nickname is the identity (no passwords). Only one connection can use a nickname at a time.

Cells are numbered row by row:

```
 0 | 1 | 2
---+---+---
 3 | 4 | 5
---+---+---
 6 | 7 | 8
```

### Server → client events (sent without being asked)

| Event | Meaning |
|---|---|
| `220 MATCH <X\|O> <opp_nick> <opp_rating> <clock_ms>` | You were paired. X moves first. |
| `222 OPP_READY` | Your opponent sent `READY`. |
| `230 BOARD <cells> <turn> <x_ms> <o_ms>` | The board after a move (and once at game start, when both players are ready). `cells` is 9 chars of `X`, `O` or `.`; `turn` is `X`, `O`, or `-` if the game is over; `x_ms`/`o_ms` are the time each player has left. |
| `240 RESULT <WIN\|LOSS\|DRAW> <reason> <new_rating> <delta>` | Game over. `reason` is `LINE`, `FULL`, `TIMEOUT` or `FORFEIT`. |
| `210 QUEUED` | Sent about 1.5 s after RESULT (`TTT_REQUEUE_DELAY_MS`): you are back in the queue. |

### Match found: ready check

After `220 MATCH` both players are `MATCHED`. The server waits up to `TTT_READY_MS` (10 s) for a `READY` from each:

- Both ready: the game starts with `230 BOARD` to both, and X's clock starts then.
- Time runs out: the match is called off, with no rating change. A player who sent `READY` gets `210 QUEUED` (back in the queue, at the front). A player who didn't gets `211 LEFT_QUEUE` (back in the lobby).
- A player who disconnects while `MATCHED` counts as not ready; the other is re-queued at once.

The server picks X and O at random when it pairs them. The client's coin-flip animation on the match-found screen only reveals the side in `220 MATCH`, and the client sends `READY` only after that, so a fast player can't skip past seeing it. The client also sends `STATS <opp_nick>` to show the opponent's record on that screen.

### Errors

| Code | Keyword | When |
|---|---|---|
| 400 | `BAD_COMMAND` | unknown command or bad syntax |
| 401 | `NOT_LOGGED_IN` | command before LOGIN |
| 403 | `WRONG_STATE` | command not allowed in your current state |
| 405 | `NOT_YOUR_TURN` | |
| 406 | `CELL_TAKEN` | |
| 407 | `BAD_CELL` | cell is not 0..8 |
| 409 | `NICK_TAKEN` | another connection is using that nickname |
| 410 | `BAD_NICK` | invalid characters or length |
| 413 | `LINE_TOO_LONG` | the server drops the connection after sending this |
| 500 | `SERVER_ERROR` | |

## 3. Bullet clock

- Chess-clock style: each player gets `TTT_CLOCK_MS` (6000 ms) for the **whole game**. Only the clock of the player to move runs.
- The server's clock is the one that counts. The client counts down on screen from the last `230 BOARD` values, so the display looks live.
- When a clock reaches 0, that player loses with `TIMEOUT`.
- If a player disconnects during a game, the opponent wins with `FORFEIT`.
- *Open question for the group:* a 6 s clock for the whole game (current plan) or a 6 s limit per move that resets each turn? Only the `match.c` logic and this section would change.

## 4. Example session

```
C: LOGIN alice
S: 200 WELCOME alice 1200 0 0 0 0 0
C: JOIN
S: 210 QUEUED
S: 220 MATCH X bob 1185 6000
C: STATS bob
S: 250 STATS bob 1185 7 9 2 0 3
C: READY
S: 222 OPP_READY
S: 230 BOARD ......... X 6000 6000
C: MOVE 4
S: 230 BOARD ....X.... O 5310 6000
C: MOVE 0
S: 405 NOT_YOUR_TURN
...
S: 240 RESULT WIN LINE 1216 +16
S: 210 QUEUED
S: 220 MATCH O carol 1230 6000
C: READY
...
```
