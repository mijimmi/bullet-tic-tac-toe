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
- Some networks (campus Wi-Fi, for example) block broadcast. Fallback: `ttt_client --server IPV4[:PORT]`.

## 2. Game connection (TCP)

- Default port `45455` (`TTT_DEFAULT_TCP_PORT`).
- ASCII text, one message per line, ending in `\n` (accept `\r\n` too). Max 256 bytes per line.
- Client → server: `COMMAND [arg]`. Commands are uppercase and case-sensitive.
- Server → client: `<code> <KEYWORD> [fields...]`, with fields separated by single spaces.
- Codes: `2xx` = OK or event, `4xx` = the client did something wrong, `5xx` = server fault.

### Connection states (tracked by the server)

```
CONNECTED --LOGIN--> LOBBY --JOIN--> WAITING --paired--> MATCHED --both READY--> IN_GAME
                       ^               ^  |               ^  |                      |
                       |               |  +--LEAVE--> LOBBY  |              round over
                       |               +--foe not ready------+                      v
                       +------------------you not ready------+                 ROUND_OVER
                       |               |                     ^                      |
                       |               |                     +----both REMATCH------+
                       |               +--LEAVE (either), or match over + 10 s------+
                       +------------------you didn't choose in 10 s ----------------+
```

A **match** is up to `TTT_SET_MAX_ROUNDS` (5) rounds against the same opponent, ending early once someone has `TTT_SET_WINS_NEEDED` (3) round wins. A draw uses up a round. There is no automatic re-queue after a round: see [Rounds and rematches](#rounds-and-rematches).

The server rejects a command sent in the wrong state with `403 WRONG_STATE`.

### Client → server commands

| Command | Allowed in | Success reply |
|---|---|---|
| `LOGIN <nick>` | CONNECTED | `200 WELCOME <nick> <rating> <w> <l> <d> <streak> <best_streak>` |
| `JOIN` | LOBBY | `210 QUEUED` |
| `LEAVE` | WAITING | `211 LEFT_QUEUE` |
| `LEAVE` | ROUND_OVER ("leave match") | `210 QUEUED` to **both** players |
| `READY` | MATCHED | none to you; your opponent gets `222 OPP_READY` |
| `REMATCH` | ROUND_OVER, match not over | none to you; your opponent gets `223 OPP_REMATCH` |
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
| `220 MATCH <X\|O> <opp_nick> <opp_rating> <clock_ms> [<round>]` | You were paired (round 1), or both chose `REMATCH` (round 2+). X moves first. A missing `round` means 1. |
| `222 OPP_READY` | Your opponent sent `READY`. |
| `223 OPP_REMATCH` | Your opponent sent `REMATCH`. |
| `230 BOARD <cells> <turn> <x_ms> <o_ms>` | The board after a move (and once at game start, when both players are ready). `cells` is 9 chars of `X`, `O` or `.`; `turn` is `X`, `O`, or `-` if the game is over; `x_ms`/`o_ms` are the time each player has left. |
| `240 RESULT <WIN\|LOSS\|DRAW> <reason> <new_rating> <delta>` | The round is over. `reason` is `LINE`, `FULL`, `TIMEOUT` or `FORFEIT`. Rating and W-L-D change after **every round**. |
| `231 SET <your_wins> <opp_wins> <draws> <over>` | Right after every `240 RESULT`: the match score so far, from your side. `over` is `1` when no more rounds can be played. |
| `210 QUEUED` | You are back in the queue: the match ended (someone chose leave, or it was over and 10 s passed), or a ready check failed. |

### Match found: ready check

After `220 MATCH` both players are `MATCHED`. The server waits up to `TTT_READY_MS` (10 s) for a `READY` from each:

- Both ready: the game starts with `230 BOARD` to both. X's clock starts `TTT_GET_READY_MS` (1.25 s) after that, so nobody loses time while the board appears; a `MOVE` before then gets `403 WRONG_STATE`. The client shows GET READY with a draining bar for that moment, then GO!.
- Time runs out: the match is called off, with no rating change. A player who sent `READY` gets `210 QUEUED` (back in the queue, at the front). A player who didn't gets `211 LEFT_QUEUE` (back in the lobby).
- A player who disconnects while `MATCHED` counts as not ready; the other is re-queued at once.

The server picks X and O at random for every round (each `220 MATCH`). The client's coin-flip animation on the match-found screen only reveals the side in `220 MATCH`, and the client sends `READY` only after that, so a fast player can't skip past seeing it. The client also sends `STATS <opp_nick>` to show the opponent's record on that screen.

### Rounds and rematches

After each round's `240 RESULT` + `231 SET`, both players are `ROUND_OVER`:

- The client shows the final board for `TTT_ROUND_END_MS` (1.5 s), then the result with REMATCH and FIND NEW FOE buttons. The server gives both players `TTT_ROUND_END_MS + TTT_REMATCH_MS` (1.5 s + 10 s) from the RESULT to choose.
- Both send `REMATCH`: a new `220 MATCH` with the next round number. Sides are flipped again, and the ready check above runs again (the client's screen says "ROUND N" instead of "MATCH FOUND!").
- Either sends `LEAVE`: the match ends and both get `210 QUEUED`. If both send it at once, the second `LEAVE` arrives in `WAITING` and takes its sender out of the queue (`210`, then `211 LEFT_QUEUE`); the client sends `JOIN` again if it's still on the queue screen.
- Time runs out: a player who sent `REMATCH` gets `210 QUEUED`; a player who chose nothing gets `211 LEFT_QUEUE` (back to the lobby/title).
- Once `231 SET ... 1` says the match is over, `REMATCH` gets `403 WRONG_STATE`. Only `LEAVE` remains, and if nobody sends it, both get `210 QUEUED` when the time runs out.
- After a match ends by `LEAVE` or by the time running out, the server doesn't pair those two players with each other again for 10 s, so FIND NEW FOE finds someone else if anyone else is waiting. After that they can be paired again, so two people alone on the server can keep playing. Nothing changes on the wire.
- A player who disconnects mid-round loses that round by `FORFEIT` and the match ends; the other gets `240`, `231` and then `210 QUEUED`.

There is no "match winner" message or screen; only rounds have results.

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

- Chess-clock style: each player gets `TTT_CLOCK_MS` (5000 ms) for the **whole round**. Only the clock of the player to move runs. Nothing is added back after a move.
- The server's clock is the one that counts. The client counts down on screen from the last `230 BOARD` values, so the display looks live.
- When a clock reaches 0, that player loses with `TIMEOUT`.
- If a player disconnects during a round, the opponent wins with `FORFEIT`.
- `common/src/round.c` has the board + clock logic as pure functions (`ttt_round_*`); the server's `match.c` can use it directly.

## 4. Example session

```
C: LOGIN alice
S: 200 WELCOME alice 1200 0 0 0 0 0
C: JOIN
S: 210 QUEUED
S: 220 MATCH X bob 1185 5000 1
C: STATS bob
S: 250 STATS bob 1185 7 9 2 0 3
C: READY
S: 222 OPP_READY
S: 230 BOARD ......... X 5000 5000
C: MOVE 4
S: 230 BOARD ....X.... O 4310 5000
C: MOVE 0
S: 405 NOT_YOUR_TURN
...
S: 230 BOARD XXXOO.... - 5120 4890
S: 240 RESULT WIN LINE 1216 +16
S: 231 SET 1 0 0 0
C: REMATCH
S: 223 OPP_REMATCH
S: 220 MATCH O bob 1169 5000 2
C: READY
...
S: 240 RESULT LOSS TIMEOUT 1201 -15
S: 231 SET 1 3 0 1
C: LEAVE
S: 210 QUEUED
S: 220 MATCH O carol 1230 5000 1
```
