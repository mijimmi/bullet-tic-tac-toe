/*
 * Tiny test runner, no dependencies. Add a function, list it in main().
 * Run with:  ctest --test-dir build --output-on-failure
 */
#include <stdio.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h>   /* chmod */
#include <unistd.h>     /* geteuid */
#endif

#include "board.h"
#include "match.h"
#include "matchmaker.h"
#include "net.h"
#include "net/local_server.h"
#include "net/net_client.h"
#include "players.h"
#include "protocol.h"
#include "rating.h"
#include "round.h"
#include "set.h"

static int failures = 0;

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n",              \
                    __FILE__, __LINE__, #cond);                       \
            failures++;                                               \
        }                                                             \
    } while (0)

static void test_constants(void)
{
    CHECK(TTT_BOARD_CELLS == 9);
    CHECK(TTT_DISCOVERY_PORT != TTT_DEFAULT_TCP_PORT);
    CHECK(strcmp(ttt_command_name(TTT_CMD_MOVE), "MOVE") == 0);
    CHECK(strcmp(ttt_command_name(TTT_CMD_REMATCH), "REMATCH") == 0);
    CHECK(TTT_CLOCK_MS == 5000);
}

/* ---- Protocol parsing -------------------------------------------------------- */

static void test_parse_command(void)
{
    char arg[32];

    /* Every keyword is recognized. */
    CHECK(ttt_parse_command("LOGIN alice", arg, sizeof arg) == TTT_CMD_LOGIN);
    CHECK(strcmp(arg, "alice") == 0);
    CHECK(ttt_parse_command("JOIN", arg, sizeof arg) == TTT_CMD_JOIN);
    CHECK(ttt_parse_command("LEAVE", arg, sizeof arg) == TTT_CMD_LEAVE);
    CHECK(ttt_parse_command("MOVE 4", arg, sizeof arg) == TTT_CMD_MOVE);
    CHECK(strcmp(arg, "4") == 0);
    CHECK(ttt_parse_command("READY", arg, sizeof arg) == TTT_CMD_READY);
    CHECK(ttt_parse_command("REMATCH", arg, sizeof arg) == TTT_CMD_REMATCH);
    CHECK(ttt_parse_command("STATS", arg, sizeof arg) == TTT_CMD_STATS);
    CHECK(ttt_parse_command("STATS bob", arg, sizeof arg) == TTT_CMD_STATS);
    CHECK(strcmp(arg, "bob") == 0);
    CHECK(ttt_parse_command("PING", arg, sizeof arg) == TTT_CMD_PING);
    CHECK(ttt_parse_command("QUIT", arg, sizeof arg) == TTT_CMD_QUIT);

    /* No argument: arg comes back empty, not left over from the last call. */
    CHECK(ttt_parse_command("JOIN", arg, sizeof arg) == TTT_CMD_JOIN);
    CHECK(arg[0] == '\0');

    /* Case-sensitive, exact keywords only. */
    CHECK(ttt_parse_command("move 4", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(ttt_parse_command("MOVES 4", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(ttt_parse_command("MOV", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(ttt_parse_command("", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(ttt_parse_command(" JOIN", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(ttt_parse_command("HELLO world", arg, sizeof arg) == TTT_CMD_UNKNOWN);
    CHECK(arg[0] == '\0');

    /* The parser only splits; checking the argument is the command's job. */
    CHECK(ttt_parse_command("MOVE abc", arg, sizeof arg) == TTT_CMD_MOVE);
    CHECK(strcmp(arg, "abc") == 0);

    /* A long argument is cut to fit, never written past arg_len. */
    {
        char small[4] = { 'x', 'x', 'x', 'x' };
        CHECK(ttt_parse_command("LOGIN abcdefgh", small, sizeof small) == TTT_CMD_LOGIN);
        CHECK(strcmp(small, "abc") == 0);
    }

    /* The caller may not want the argument at all. */
    CHECK(ttt_parse_command("PING", NULL, 0) == TTT_CMD_PING);
}

static void test_nick_is_valid(void)
{
    CHECK(ttt_nick_is_valid("alice") == 1);
    CHECK(ttt_nick_is_valid("A") == 1);
    CHECK(ttt_nick_is_valid("Player_1-x") == 1);
    CHECK(ttt_nick_is_valid("abcdefghijklmnop") == 1);   /* 16: the limit */

    CHECK(ttt_nick_is_valid("") == 0);
    CHECK(ttt_nick_is_valid("abcdefghijklmnopq") == 0);  /* 17: too long */
    CHECK(ttt_nick_is_valid("bad nick") == 0);           /* space */
    CHECK(ttt_nick_is_valid("semi;colon") == 0);
    CHECK(ttt_nick_is_valid("dot.name") == 0);
    CHECK(ttt_nick_is_valid("caf\xc3\xa9") == 0);        /* non-ASCII */
    CHECK(ttt_nick_is_valid(NULL) == 0);
}

/* ---- Matchmaker ------------------------------------------------------------- */

/* Records what matchmaker_tick pairs. */
typedef struct {
    int n;
    int a[8], b[8];
} mm_pairs;

static void mm_record(int conn_a, int conn_b, void *user)
{
    mm_pairs *p = (mm_pairs *)user;
    if (p->n < 8) {
        p->a[p->n] = conn_a;
        p->b[p->n] = conn_b;
        p->n++;
    }
}

/* Pairs formed at time now (ms), from a clean record. */
static mm_pairs mm_tick_at(long long now)
{
    mm_pairs p;
    memset(&p, 0, sizeof p);
    matchmaker_tick(now, mm_record, &p);
    return p;
}

static void mm_reset(void)
{
    int i;
    for (i = 0; i < TTT_MAX_CLIENTS; i++) {
        matchmaker_remove(i);
        matchmaker_forget(i);
    }
}

static int mm_paired(const mm_pairs *p, int x, int y)
{
    int i;
    for (i = 0; i < p->n; i++)
        if ((p->a[i] == x && p->b[i] == y) || (p->a[i] == y && p->b[i] == x))
            return 1;
    return 0;
}

static void test_matchmaker(void)
{
    mm_pairs p;

    /* One player alone: nobody to play. */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    p = mm_tick_at(0);
    CHECK(p.n == 0);

    /* Close ratings (gap 50, window 100) meet at once, and leave the queue. */
    matchmaker_enqueue(2, 1250, 0);
    p = mm_tick_at(0);
    CHECK(p.n == 1 && mm_paired(&p, 1, 2));
    p = mm_tick_at(1000);
    CHECK(p.n == 0);

    /* Gap 400: the window is 100 + 50/s, so it reaches 400 at exactly 6 s. */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    matchmaker_enqueue(2, 1600, 0);
    CHECK(mm_tick_at(0).n == 0);
    CHECK(mm_tick_at(5999).n == 0);
    p = mm_tick_at(6000);
    CHECK(p.n == 1 && mm_paired(&p, 1, 2));

    /* The closest rating inside the window wins, not the first one found. */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    matchmaker_enqueue(2, 1290, 100);
    matchmaker_enqueue(3, 1210, 200);
    p = mm_tick_at(200);
    CHECK(p.n == 1 && mm_paired(&p, 1, 3));
    p = mm_tick_at(300);
    CHECK(p.n == 0);   /* 2 is left on its own */

    /* Oldest first: 1 has waited longest, so it picks before 3 does,
     * even though 3 and 4 are a closer pair. */
    mm_reset();
    matchmaker_enqueue(1, 1300, 0);
    matchmaker_enqueue(3, 1240, 2000);
    matchmaker_enqueue(4, 1235, 2000);
    p = mm_tick_at(2000);   /* 1's window is 200: 3 (gap 60) is closest */
    CHECK(p.n == 1 && mm_paired(&p, 1, 3));

    /* Two pairs can form in the same tick. */
    mm_reset();
    matchmaker_enqueue(1, 1000, 0);
    matchmaker_enqueue(2, 1500, 0);
    matchmaker_enqueue(3, 1010, 0);
    matchmaker_enqueue(4, 1520, 0);
    p = mm_tick_at(0);
    CHECK(p.n == 2 && mm_paired(&p, 1, 3) && mm_paired(&p, 2, 4));

    /* Someone who left the queue is never paired. */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    matchmaker_enqueue(2, 1200, 0);
    matchmaker_remove(2);
    CHECK(mm_tick_at(0).n == 0);

    /* Joining twice doesn't put you in twice (you can't play yourself). */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    matchmaker_enqueue(1, 1200, 0);
    CHECK(mm_tick_at(0).n == 0);

    /* enqueue_front jumps the queue: the front player picks before whoever
     * waited longest. Only 3, with 2 (gap 5) inside its window, would pick 2;
     * 1 (gap 60, waited 2 s) would have picked 2 instead. */
    mm_reset();
    matchmaker_enqueue(1, 1300, 0);
    matchmaker_enqueue(2, 1240, 2000);
    matchmaker_enqueue_front(3, 1235, 2000);
    p = mm_tick_at(2000);
    CHECK(p.n == 1 && mm_paired(&p, 2, 3));

    /* Moving someone already queued to the front doesn't leave a copy behind. */
    mm_reset();
    matchmaker_enqueue(1, 1200, 0);
    matchmaker_enqueue(2, 1200, 0);
    matchmaker_enqueue_front(2, 1200, 0);
    p = mm_tick_at(0);
    CHECK(p.n == 1 && mm_paired(&p, 1, 2));
    CHECK(mm_tick_at(1000).n == 0);

    /* Two who just left each other (FIND NEW FOE) aren't paired again until
     * the cooldown is over; then they are, so two alone can still play. */
    mm_reset();
    matchmaker_avoid(1, 2, 10000 + MM_AVOID_MS);
    matchmaker_enqueue(1, 1200, 10000);
    matchmaker_enqueue(2, 1210, 10000);
    CHECK(mm_tick_at(10000).n == 0);
    CHECK(mm_tick_at(10000 + MM_AVOID_MS - 1).n == 0);
    p = mm_tick_at(10000 + MM_AVOID_MS);
    CHECK(p.n == 1 && mm_paired(&p, 1, 2));

    /* Someone else who joins during the cooldown is paired first, even with a
     * wider rating gap than the pair that's waiting it out. */
    mm_reset();
    matchmaker_avoid(1, 2, 10000 + MM_AVOID_MS);
    matchmaker_enqueue(1, 1200, 10000);
    matchmaker_enqueue(2, 1200, 10000);
    matchmaker_enqueue(3, 1280, 11000);
    p = mm_tick_at(11000);
    CHECK(p.n == 1 && (mm_paired(&p, 1, 3) || mm_paired(&p, 2, 3)));

    /* The cooldown is only for that pair: each can play anyone else. */
    mm_reset();
    matchmaker_avoid(1, 2, 10000 + MM_AVOID_MS);
    matchmaker_enqueue(2, 1200, 10000);
    matchmaker_enqueue(4, 1200, 10000);
    p = mm_tick_at(10000);
    CHECK(p.n == 1 && mm_paired(&p, 2, 4));

    /* A connection that closes is forgotten, so whoever reuses its slot isn't
     * blocked from playing the other one. */
    mm_reset();
    matchmaker_avoid(1, 2, 10000 + MM_AVOID_MS);
    matchmaker_forget(2);
    matchmaker_enqueue(1, 1200, 10000);
    matchmaker_enqueue(2, 1200, 10000);
    p = mm_tick_at(10000);
    CHECK(p.n == 1 && mm_paired(&p, 1, 2));
    mm_reset();
}

/* ---- Match record (server/src/match.c) ----------------------------------------- */

static void test_match(void)
{
    static const int DRAW[9] = { 0, 1, 2, 4, 3, 5, 7, 6, 8 };
    match m;
    ttt_round *r = &m.round;
    int i;

    match_init(&m, 3, 7, 7, 1000);   /* conn 7 plays X */
    CHECK(m.active && m.a == 3 && m.b == 7 && m.x_conn == 7 && m.o_conn == 3);
    CHECK(m.round_no == 1 && m.deadline == 1000 + TTT_READY_MS);
    CHECK(m.set.wins_a == 0 && m.set.wins_b == 0 && m.set.draws == 0);
    CHECK(match_mark_of(&m, 7) == TTT_X && match_mark_of(&m, 3) == TTT_O);

    /* GET READY: the board is up, but X's clock only starts at start_ms. */
    match_start_round(&m, 5000);
    CHECK(r->board.turn == TTT_X && r->x_ms == TTT_CLOCK_MS && r->o_ms == TTT_CLOCK_MS);
    CHECK(ttt_round_ms_left(r, TTT_X, 4000) == TTT_CLOCK_MS);
    CHECK(ttt_round_ms_left(r, TTT_X, 6000) == TTT_CLOCK_MS - 1000);
    CHECK(match_winner_conn(&m) == -1 && match_result_for_a(&m) == 0);   /* ongoing */

    /* X (conn 7 = side b) takes the top row: side b wins the round. */
    CHECK(ttt_round_move(r, TTT_X, 0, 5100) == TTT_MOVE_OK);
    CHECK(ttt_round_move(r, TTT_O, 3, 5200) == TTT_MOVE_OK);
    CHECK(ttt_round_move(r, TTT_X, 1, 5300) == TTT_MOVE_OK);
    CHECK(ttt_round_move(r, TTT_O, 4, 5400) == TTT_MOVE_OK);
    CHECK(ttt_round_move(r, TTT_X, 2, 5500) == TTT_MOVE_OK);
    CHECK(match_winner_conn(&m) == 7 && match_result_for_a(&m) == -1);

    /* Both chose REMATCH: round 2 with a new coin flip (conn 3 plays X now),
     * the match score carried over, and a fresh ready-check deadline. */
    ttt_set_record(&m.set, match_result_for_a(&m));
    match_next_round(&m, 3, 9000);
    CHECK(m.active && m.a == 3 && m.b == 7 && m.x_conn == 3 && m.o_conn == 7);
    CHECK(m.round_no == 2 && m.deadline == 9000 + TTT_READY_MS);
    CHECK(m.set.wins_a == 0 && m.set.wins_b == 1 && m.set.draws == 0);
    CHECK(match_mark_of(&m, 3) == TTT_X && match_mark_of(&m, 7) == TTT_O);
    match_next_round(&m, 7, 20000);   /* the same side can come up again */
    CHECK(m.round_no == 3 && m.x_conn == 7 && m.o_conn == 3);

    /* A draw is nobody's round: the set score stays level. */
    match_init(&m, 1, 2, 1, 0);
    match_start_round(&m, 0);
    for (i = 0; i < 9; i++)
        CHECK(ttt_round_move(r, r->board.turn, DRAW[i], 100 * (i + 1)) == TTT_MOVE_OK);
    CHECK(r->winner == TTT_EMPTY);
    CHECK(match_winner_conn(&m) == -1 && match_result_for_a(&m) == 0);

    /* X (conn 1 = side a) leaves: O wins by FORFEIT, side a loses the round. */
    match_init(&m, 1, 2, 1, 0);
    match_start_round(&m, 0);
    ttt_round_forfeit(r, TTT_X, 100);
    CHECK(r->end == TTT_END_FORFEIT && match_winner_conn(&m) == 2);
    CHECK(match_result_for_a(&m) == -1);
}

/* ---- Board ------------------------------------------------------------------ */

/* Plays cells in order, X first, alternating. Returns the last result. */
static ttt_move_result play_all(ttt_board *b, const int *cells, int n)
{
    ttt_move_result r = TTT_MOVE_OK;
    int i;
    for (i = 0; i < n && r == TTT_MOVE_OK; i++)
        r = ttt_board_play(b, b->turn, cells[i]);
    return r;
}

static void test_board_start(void)
{
    ttt_board b;
    char s[TTT_BOARD_CELLS + 1];
    ttt_board_init(&b);
    ttt_board_to_string(&b, s);
    CHECK(strcmp(s, ".........") == 0);
    CHECK(b.turn == TTT_X);
    CHECK(ttt_board_outcome(&b) == TTT_ONGOING);
}

static void test_every_win_line(void)
{
    static const int LINES[8][3] = {
        { 0, 1, 2 }, { 3, 4, 5 }, { 6, 7, 8 }, { 0, 3, 6 },
        { 1, 4, 7 }, { 2, 5, 8 }, { 0, 4, 8 }, { 2, 4, 6 },
    };
    int i, j, k;
    for (i = 0; i < 8; i++) {
        /* X takes the line; O plays the first cells off it. Check both marks. */
        for (k = 0; k < 2; k++) {
            ttt_board b;
            int others[6], n = 0, line[3], c;
            ttt_mark who = k == 0 ? TTT_X : TTT_O;
            for (c = 0; c < 9 && n < 6; c++)
                if (c != LINES[i][0] && c != LINES[i][1] && c != LINES[i][2])
                    others[n++] = c;
            ttt_board_init(&b);
            if (who == TTT_O)   /* X wastes a move first so O is the one who completes */
                ttt_board_play(&b, TTT_X, others[n - 1]);
            for (j = 0; j < 3; j++) {
                CHECK(ttt_board_outcome(&b) == TTT_ONGOING);
                CHECK(ttt_board_play(&b, who, LINES[i][j]) == TTT_MOVE_OK);
                if (j < 2)
                    CHECK(ttt_board_play(&b, b.turn, others[j]) == TTT_MOVE_OK);
            }
            CHECK(ttt_board_outcome(&b) == (who == TTT_X ? TTT_X_WINS : TTT_O_WINS));
            CHECK(ttt_board_winning_line(&b, line) == who);
            CHECK(line[0] == LINES[i][0] && line[1] == LINES[i][1] && line[2] == LINES[i][2]);
        }
    }
}

static void test_draw(void)
{
    /* X O X / X O O / O X X */
    static const int MOVES[9] = { 0, 1, 2, 4, 3, 5, 7, 6, 8 };
    ttt_board b;
    ttt_board_init(&b);
    CHECK(play_all(&b, MOVES, 9) == TTT_MOVE_OK);
    CHECK(ttt_board_outcome(&b) == TTT_DRAW);
    CHECK(ttt_board_winning_line(&b, NULL) == TTT_EMPTY);
    CHECK(ttt_board_play(&b, b.turn, 0) == TTT_MOVE_GAME_OVER);
}

static void test_illegal_moves(void)
{
    static const int WIN[5] = { 0, 3, 1, 4, 2 };   /* X takes the top row */
    ttt_board b;
    char s[TTT_BOARD_CELLS + 1];

    ttt_board_init(&b);
    CHECK(ttt_board_play(&b, TTT_O, 4) == TTT_MOVE_NOT_YOUR_TURN);
    CHECK(ttt_board_play(&b, TTT_X, -1) == TTT_MOVE_BAD_CELL);
    CHECK(ttt_board_play(&b, TTT_X, 9) == TTT_MOVE_BAD_CELL);
    CHECK(ttt_board_play(&b, TTT_X, 4) == TTT_MOVE_OK);
    CHECK(ttt_board_play(&b, TTT_O, 4) == TTT_MOVE_CELL_TAKEN);
    CHECK(ttt_board_play(&b, TTT_X, 0) == TTT_MOVE_NOT_YOUR_TURN);
    ttt_board_to_string(&b, s);
    CHECK(strcmp(s, "....X....") == 0);   /* rejected moves change nothing */
    CHECK(b.turn == TTT_O);

    ttt_board_init(&b);
    CHECK(play_all(&b, WIN, 5) == TTT_MOVE_OK);
    CHECK(ttt_board_play(&b, TTT_O, 8) == TTT_MOVE_GAME_OVER);
}

static void test_board_wire_form(void)
{
    ttt_board b;
    char s[TTT_BOARD_CELLS + 1];
    CHECK(ttt_board_from_string(&b, "X.O..X...", 'O'));
    CHECK(b.turn == TTT_O);
    ttt_board_to_string(&b, s);
    CHECK(strcmp(s, "X.O..X...") == 0);
    CHECK(ttt_board_from_string(&b, "XXX.OO...", '-'));
    CHECK(ttt_board_outcome(&b) == TTT_X_WINS);
    CHECK(!ttt_board_from_string(&b, "X.O", 'X'));
    CHECK(!ttt_board_from_string(&b, "X.Q......", 'X'));
    CHECK(!ttt_board_from_string(&b, ".........", 'Z'));
}

/* ---- Round: board + clocks --------------------------------------------------- */

static void test_round_clocks(void)
{
    ttt_round r;
    ttt_round_start(&r, 7000, 1000);
    CHECK(ttt_round_ms_left(&r, TTT_X, 3000) == 5000);   /* X's clock runs */
    CHECK(ttt_round_ms_left(&r, TTT_O, 3000) == 7000);   /* O's doesn't */
    CHECK(ttt_round_move(&r, TTT_X, 4, 3000) == TTT_MOVE_OK);
    CHECK(r.x_ms == 5000);
    CHECK(ttt_round_ms_left(&r, TTT_X, 9000) == 5000);   /* stopped after the move */
    CHECK(ttt_round_ms_left(&r, TTT_O, 4500) == 5500);
    CHECK(ttt_round_turn_char(&r) == 'O');
    /* A rejected move costs nothing. */
    CHECK(ttt_round_move(&r, TTT_X, 0, 4000) == TTT_MOVE_NOT_YOUR_TURN);
    CHECK(ttt_round_move(&r, TTT_O, 4, 4000) == TTT_MOVE_CELL_TAKEN);
    CHECK(ttt_round_ms_left(&r, TTT_O, 4000) == 6000);
    CHECK(ttt_round_ms_until_timeout(&r, 4000) == 6000);
}

static void test_round_timeout(void)
{
    ttt_round r;

    /* Nobody moves: the side to move flags on the tick. */
    ttt_round_start(&r, 7000, 0);
    CHECK(ttt_round_tick(&r, 6999) == 0);
    CHECK(ttt_round_tick(&r, 7000) == 1);
    CHECK(r.end == TTT_END_TIMEOUT);
    CHECK(r.winner == TTT_O);
    CHECK(ttt_round_turn_char(&r) == '-');
    CHECK(ttt_round_ms_left(&r, TTT_X, 9000) == 0);
    CHECK(ttt_round_tick(&r, 8000) == 0);   /* only ends once */

    /* A legal move that arrives too late still loses on time. */
    ttt_round_start(&r, 7000, 0);
    CHECK(ttt_round_move(&r, TTT_X, 4, 1000) == TTT_MOVE_OK);
    CHECK(ttt_round_move(&r, TTT_O, 0, 8001) == TTT_MOVE_GAME_OVER);
    CHECK(r.end == TTT_END_TIMEOUT && r.winner == TTT_X);
    CHECK(r.board.cells[0] == TTT_EMPTY);

    /* Time is per round, not per move: it doesn't come back. */
    ttt_round_start(&r, 7000, 0);
    CHECK(ttt_round_move(&r, TTT_X, 0, 3000) == TTT_MOVE_OK);
    CHECK(ttt_round_move(&r, TTT_O, 4, 3100) == TTT_MOVE_OK);
    CHECK(ttt_round_move(&r, TTT_X, 1, 6000) == TTT_MOVE_OK);   /* X used 3000 + 2900 */
    CHECK(ttt_round_move(&r, TTT_O, 2, 6100) == TTT_MOVE_OK);
    CHECK(ttt_round_ms_left(&r, TTT_X, 6100) == 1100);
    CHECK(ttt_round_tick(&r, 7199) == 0);
    CHECK(ttt_round_tick(&r, 7200) == 1);
    CHECK(r.winner == TTT_O);
}

static void test_round_endings(void)
{
    static const int WIN[5] = { 0, 3, 1, 4, 2 };
    static const int DRAW[9] = { 0, 1, 2, 4, 3, 5, 7, 6, 8 };
    ttt_round r;
    int i;

    ttt_round_start(&r, 7000, 0);
    for (i = 0; i < 5; i++)
        CHECK(ttt_round_move(&r, r.board.turn, WIN[i], 100 * (i + 1)) == TTT_MOVE_OK);
    CHECK(r.end == TTT_END_LINE && r.winner == TTT_X);
    CHECK(ttt_round_move(&r, TTT_O, 8, 700) == TTT_MOVE_GAME_OVER);

    ttt_round_start(&r, 7000, 0);
    for (i = 0; i < 9; i++)
        CHECK(ttt_round_move(&r, r.board.turn, DRAW[i], 100 * (i + 1)) == TTT_MOVE_OK);
    CHECK(r.end == TTT_END_FULL && r.winner == TTT_EMPTY);

    ttt_round_start(&r, 7000, 0);
    ttt_round_forfeit(&r, TTT_X, 500);
    CHECK(r.end == TTT_END_FORFEIT && r.winner == TTT_O);
}

/* ---- Set: up to 5 rounds, first to 3 ------------------------------------------- */

static void test_set(void)
{
    ttt_set s;

    /* Early end at 3 wins. */
    ttt_set_init(&s);
    ttt_set_record(&s, 1);
    ttt_set_record(&s, -1);
    ttt_set_record(&s, 1);
    CHECK(!ttt_set_over(&s));
    ttt_set_record(&s, 1);
    CHECK(ttt_set_over(&s));
    CHECK(ttt_set_rounds_played(&s) == 4);
    CHECK(ttt_set_leader(&s) == 1);
    ttt_set_record(&s, -1);   /* ignored once over */
    CHECK(s.wins_b == 1);

    /* 3-0 ends after three rounds. */
    ttt_set_init(&s);
    ttt_set_record(&s, -1);
    ttt_set_record(&s, -1);
    ttt_set_record(&s, -1);
    CHECK(ttt_set_over(&s) && ttt_set_rounds_played(&s) == 3 && ttt_set_leader(&s) == -1);

    /* The 5-round cap: 1-1 with three draws is over, and level. */
    ttt_set_init(&s);
    ttt_set_record(&s, 1);
    ttt_set_record(&s, 0);
    ttt_set_record(&s, -1);
    ttt_set_record(&s, 0);
    CHECK(!ttt_set_over(&s));
    ttt_set_record(&s, 0);
    CHECK(ttt_set_over(&s));
    CHECK(s.wins_a == 1 && s.wins_b == 1 && s.draws == 3);
    CHECK(ttt_set_leader(&s) == 0);

    /* 2-1 with two draws: over, a leads. */
    ttt_set_init(&s);
    ttt_set_record(&s, 1);
    ttt_set_record(&s, 1);
    ttt_set_record(&s, -1);
    ttt_set_record(&s, 0);
    ttt_set_record(&s, 0);
    CHECK(ttt_set_over(&s) && ttt_set_leader(&s) == 1);
}

/* ---- Rating ------------------------------------------------------------------- */

static void test_rating(void)
{
    int a = 1200, b = 1200;
    double e = ttt_rating_expected(1200, 1200);
    CHECK(e > 0.4999 && e < 0.5001);
    e = ttt_rating_expected(1600, 1200);
    CHECK(e > 0.909 && e < 0.910);   /* 400 points ahead: ~10 to 1 */

    ttt_rating_update(&a, &b, TTT_SCORE_WIN);
    CHECK(a == 1216 && b == 1184);
    a = b = 1200;
    ttt_rating_update(&a, &b, TTT_SCORE_DRAW);
    CHECK(a == 1200 && b == 1200);
    a = 1200, b = 1184;
    ttt_rating_update(&a, &b, TTT_SCORE_LOSS);
    CHECK(a + b == 2384);   /* points change hands, never appear */
    CHECK(a < 1200 && b > 1184);
    CHECK(ttt_rating_delta(1200, 1200, TTT_SCORE_LOSS) == -16);
}

/* ---- Player stats (server/src/players.c) --------------------------------------- */

/* Field by field: memcmp would also compare the struct's padding bytes. */
static int same_stats(const player_stats *x, const player_stats *y)
{
    return strcmp(x->nick, y->nick) == 0 && x->rating == y->rating && x->wins == y->wins &&
           x->losses == y->losses && x->draws == y->draws && x->streak == y->streak &&
           x->best_streak == y->best_streak;
}

/* Deletes the stats file and players_save's temp file, if either is there. */
static void remove_stats_files(const char *path)
{
    char tmp[64];
    remove(path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    remove(tmp);
}

static void test_players(void)
{
    const char *path = "ttt_test_stats.txt";
    player_stats *a, *b, *c;
    FILE *f;
    int delta;

    remove_stats_files(path);   /* left over from a run that failed midway */

    /* New player: 1200, everything else 0. Found again by nick, same slot. */
    CHECK(players_find("pl_alice") == NULL);
    a = players_get_or_create("pl_alice");
    CHECK(a != NULL && strcmp(a->nick, "pl_alice") == 0);
    CHECK(a->rating == TTT_RATING_START && a->wins == 0 && a->losses == 0 && a->draws == 0 &&
          a->streak == 0 && a->best_streak == 0);
    CHECK(players_find("pl_alice") == a && players_get_or_create("pl_alice") == a);
    CHECK(players_find("PL_ALICE") == NULL);   /* nicks are case-sensitive */

    /* Invalid nicks are never stored. */
    CHECK(players_get_or_create("bad nick") == NULL);
    CHECK(players_get_or_create("") == NULL);
    CHECK(players_get_or_create("seventeen_chars_x") == NULL);
    CHECK(players_find("bad nick") == NULL);

    /* A win: same numbers as ttt_rating_update, streaks counted. */
    b = players_get_or_create("pl_bob");
    delta = players_record_round(a, b, TTT_SCORE_WIN);
    CHECK(delta == 16 && a->rating == 1216 && b->rating == 1184);
    CHECK(a->wins == 1 && a->streak == 1 && a->best_streak == 1 && b->losses == 1);
    CHECK(b->streak == 0 && b->wins == 0);

    /* Another win: the streak grows, and the favourite gains less. */
    delta = players_record_round(a, b, TTT_SCORE_WIN);
    CHECK(delta == ttt_rating_delta(1216, 1184, TTT_SCORE_WIN) && delta < 16);
    CHECK(a->wins == 2 && a->streak == 2 && a->best_streak == 2);
    CHECK(a->rating + b->rating == 2400);   /* points only change hands */

    /* A draw ends the streak but keeps the best; it's a draw for both. */
    players_record_round(a, b, TTT_SCORE_DRAW);
    CHECK(a->draws == 1 && b->draws == 1 && a->streak == 0 && a->best_streak == 2);

    /* From b's side: a loss for a (the score is a's), a win for b. */
    delta = players_record_round(b, a, TTT_SCORE_WIN);
    CHECK(delta > 16);   /* the underdog wins: more than an even game's 16 */
    CHECK(b->wins == 1 && b->streak == 1 && b->best_streak == 1 && a->losses == 1);
    CHECK(a->rating + b->rating == 2400);

    /* A missing player changes nothing. */
    CHECK(players_record_round(a, NULL, TTT_SCORE_WIN) == 0);
    CHECK(players_record_round(NULL, b, TTT_SCORE_WIN) == 0);
    CHECK(a->rating + b->rating == 2400 && a->wins == 2);

    /* Save, scramble memory, load: back to what was saved. */
    a->streak = 1;   /* a streak in progress should survive the restart */
    a->wins++;
    CHECK(players_save(path) == 0);
    {
        player_stats saved_a = *a, saved_b = *b;
        a->rating = b->rating = 1;
        a->wins = b->losses = 99;
        CHECK(players_load(path) == 0);
        CHECK(same_stats(a, &saved_a));
        CHECK(same_stats(b, &saved_b));
    }

    /* Saving again replaces the existing file (rename here, MoveFileExA on
     * Windows) and leaves no temp file behind. */
    a->wins++;
    CHECK(players_save(path) == 0);
    {
        int wins = a->wins;
        char tmp[64];
        a->wins = 0;
        CHECK(players_load(path) == 0);
        CHECK(a->wins == wins);
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        f = fopen(tmp, "r");
        CHECK(f == NULL);
        if (f)
            fclose(f);
    }

    f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) {
        fputs("pl_carol 1300 4 1 0 2 3\n", f);
        fputs("bad nick 1200 0 0 0 0 0\n", f);      /* nick with a space */
        fputs("pl_dave 1200 1 2\n", f);             /* too few fields    */
        fputs("pl_erin 1200 -1 0 0 0 0\n", f);      /* negative count    */
        fputs("pl_fay 1200 0 0 0 0 0 7\n", f);      /* one field too many */
        fputs("pl_gus 1200 3 0 0 3 1\n", f);        /* streak > best     */
        fputs("pl_ivy 99999999999 0 0 0 0 0\n", f); /* doesn't fit an int */
        fputs("pl_jay -5000 0 0 0 0 0\n", f);       /* rating out of range */
        fputs("pl_kim 1200 1x 0 0 0 0\n", f);       /* not a number      */
        /* Over TTT_MAX_LINE: its tail looks like a valid line but must not load. */
        fprintf(f, "pl_head%*s pl_tail 1200 0 0 0 0 0\n", TTT_MAX_LINE, "");
        fputs("pl_hank 1250 1 0 0 1 1\n", f);       /* still read after it */
        fclose(f);
    }
    CHECK(players_load(path) == 0);
    c = players_find("pl_carol");
    CHECK(c != NULL && c->rating == 1300 && c->wins == 4 && c->losses == 1 && c->draws == 0 &&
          c->streak == 2 && c->best_streak == 3);
    CHECK(players_find("pl_dave") == NULL && players_find("pl_erin") == NULL &&
          players_find("pl_fay") == NULL && players_find("pl_gus") == NULL);
    CHECK(players_find("pl_ivy") == NULL && players_find("pl_jay") == NULL &&
          players_find("pl_kim") == NULL);
    CHECK(players_find("pl_head") == NULL && players_find("pl_tail") == NULL);
    CHECK(players_find("pl_hank") != NULL && players_find("pl_hank")->rating == 1250);
    remove_stats_files(path);

    CHECK(players_load(path) == 0);   /* missing file: first run, fine */

#ifndef _WIN32
    /* There but unreadable: an error, not a first run. (Root reads anyway.) */
    if (geteuid() != 0) {
        f = fopen(path, "w");
        CHECK(f != NULL);
        if (f)
            fclose(f);
        CHECK(chmod(path, 0) == 0);
        CHECK(players_load(path) == -1);
        chmod(path, 0644);
        remove_stats_files(path);
    }
#endif

    CHECK(players_load(NULL) == 0 && players_load("") == 0);
    CHECK(players_save(NULL) == 0 && players_save("") == 0);
    CHECK(players_find("pl_carol") == c);

    /* More players than the table holds: load what fits, but return -1 so the
     * caller won't save a cut-down file over this one. Last: fills the table. */
    f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) {
        int i;
        for (i = 0; i < TTT_MAX_PLAYERS + 10; i++)
            fprintf(f, "full%05d 1200 0 0 0 0 0\n", i);
        fclose(f);
    }
    CHECK(players_load(path) == -1);
    CHECK(players_find("full00000") != NULL);
    CHECK(players_find("full01033") == NULL);
    remove_stats_files(path);
}

/* ---- The local referee: the protocol, end to end ------------------------------ */

static long long now_ms;

/* Collects every reply into one string, one "code text" per line. */
static const char *drain(local_server *s)
{
    static char buf[4096];
    net_message m;
    size_t n = 0;
    buf[0] = '\0';
    while (local_server_poll(s, &m, now_ms) == 1 && n < sizeof buf - 300)
        n += (size_t)snprintf(buf + n, sizeof buf - n, "%d %s\n", m.code, m.text);
    return buf;
}

static const char *send_line(local_server *s, const char *line)
{
    local_server_send(s, line, now_ms);
    return drain(s);
}

/* Waits out the pairing delay; returns your side from 220 MATCH. */
static char wait_for_match(local_server *s, int round)
{
    char side = '?', nick[32];
    int rating, clock, r = 0;
    const char *out;
    now_ms += LOCAL_MATCH_DELAY_MS;
    out = drain(s);
    CHECK(sscanf(out, "220 MATCH %c %31s %d %d %d", &side, nick, &rating, &clock, &r) == 5);
    CHECK(strcmp(nick, LOCAL_FOE_NICK) == 0 && clock == TTT_CLOCK_MS && r == round);
    return side;
}

/* Plays a round where the given mark takes the top row. */
static const char *play_win_for(local_server *s, char winner)
{
    /* X takes 0 1 2 (O plays 3 4). For O: X plays 8 4 6, no line, and O takes 0 1 2. */
    static const int X_WINS[5] = { 0, 3, 1, 4, 2 };
    static const int O_WINS[6] = { 8, 0, 4, 1, 6, 2 };
    const int *m = winner == 'X' ? X_WINS : O_WINS;
    int n = winner == 'X' ? 5 : 6, i;
    const char *out = "";
    char line[16];
    for (i = 0; i < n; i++) {
        now_ms += 100;
        snprintf(line, sizeof line, "MOVE %d", m[i]);
        out = send_line(s, line);
    }
    return out;
}

static void test_local_server(void)
{
    local_server *s = local_server_create(42);
    const char *out;
    char side, line[64];
    int round, my_w = 0, my_l = 0;

    now_ms = 0;
    CHECK(strncmp(send_line(s, "JOIN"), "401 ", 4) == 0);
    CHECK(strncmp(send_line(s, "LOGIN bad name"), "410 ", 4) == 0);
    CHECK(strcmp(send_line(s, "LOGIN alice"), "200 WELCOME alice 1200 0 0 0 0 0\n") == 0);
    CHECK(strcmp(send_line(s, "JOIN"), "210 QUEUED\n") == 0);
    CHECK(strcmp(drain(s), "") == 0);   /* nobody yet */

    side = wait_for_match(s, 1);
    CHECK(strcmp(send_line(s, "STATS Rival"), "250 STATS Rival 1200 0 0 0 0 0\n") == 0);
    CHECK(strncmp(send_line(s, "MOVE 4"), "403 ", 4) == 0);   /* not ready yet */
    CHECK(strcmp(send_line(s, "READY"), "222 OPP_READY\n230 BOARD ......... X 5000 5000\n") == 0);

    /* The get-ready moment: no moves, and no clock running, until it's over. */
    now_ms += TTT_GET_READY_MS - 1;
    CHECK(strncmp(send_line(s, "MOVE 4"), "403 ", 4) == 0);
    CHECK(strcmp(drain(s), "") == 0);
    now_ms += 1;

    /* Moves go to whoever is to move; clocks only run for the mover. */
    now_ms += 1500;
    CHECK(strcmp(send_line(s, "MOVE 4"), "230 BOARD ....X.... O 3500 5000\n") == 0);
    CHECK(strncmp(send_line(s, "MOVE 4"), "406 ", 4) == 0);
    CHECK(strncmp(send_line(s, "MOVE 9"), "407 ", 4) == 0);
    CHECK(strncmp(send_line(s, "MOVE x"), "407 ", 4) == 0);

    /* O stalls for 5 s: loses on time. */
    now_ms += 5000;
    out = drain(s);
    snprintf(line, sizeof line, "230 BOARD ....X.... - 3500 0\n240 RESULT %s TIMEOUT",
             side == 'O' ? "LOSS" : "WIN");
    CHECK(strncmp(out, line, strlen(line)) == 0);
    if (side == 'O')
        my_l++;
    else
        my_w++;
    snprintf(line, sizeof line, "231 SET %d %d 0 0\n", my_w, my_l);
    CHECK(strstr(out, line) != NULL);
    CHECK(strstr(out, side == 'O' ? "1184 -16" : "1216 +16") != NULL);

    /* Rematches: each one is a new coin flip and a new round number. */
    for (round = 2; round <= TTT_SET_MAX_ROUNDS; round++) {
        int over;
        now_ms += 2000;
        out = send_line(s, "REMATCH");
        CHECK(strncmp(out, "223 OPP_REMATCH\n220 MATCH ", 26) == 0);
        CHECK(sscanf(out, "223 OPP_REMATCH\n220 MATCH %c", &side) == 1);
        snprintf(line, sizeof line, " %d\n", round);
        CHECK(strstr(out, line) != NULL);
        send_line(s, "READY");
        now_ms += TTT_GET_READY_MS;
        /* Alternate who wins so the match can run the full distance. */
        out = play_win_for(s, round % 2 ? side : (side == 'X' ? 'O' : 'X'));
        if (round % 2)
            my_w++;
        else
            my_l++;
        CHECK(strstr(out, "LINE") != NULL);
        over = my_w >= 3 || my_l >= 3 || round == TTT_SET_MAX_ROUNDS;
        snprintf(line, sizeof line, "231 SET %d %d 0 %d\n", my_w, my_l, over);
        CHECK(strstr(out, line) != NULL);
        if (over)
            break;
    }
    /* After the last round there's no rematch, only leaving. */
    CHECK(strncmp(send_line(s, "REMATCH"), "403 ", 4) == 0);
    CHECK(strcmp(send_line(s, "LEAVE"), "210 QUEUED\n") == 0);

    /* A fresh match starts back at round 1 with a 0-0 score. */
    side = wait_for_match(s, 1);
    send_line(s, "READY");
    now_ms += TTT_GET_READY_MS;
    out = play_win_for(s, side);
    CHECK(strstr(out, "231 SET 1 0 0 0\n") != NULL);

    /* No choice within the window: out to the lobby. */
    now_ms += TTT_ROUND_END_MS + TTT_REMATCH_MS;
    CHECK(strcmp(drain(s), "211 LEFT_QUEUE\n") == 0);

    /* Stats survive (same nick, same program run). */
    out = send_line(s, "STATS alice");
    CHECK(strncmp(out, "250 STATS alice ", 16) == 0);
    {
        int r, w, l, d;
        CHECK(sscanf(out, "250 STATS alice %d %d %d %d", &r, &w, &l, &d) == 4);
        CHECK(w == my_w + 1 && l == my_l && d == 0);
    }

    /* Ready check that nobody answers: out to the lobby too. */
    send_line(s, "JOIN");
    wait_for_match(s, 1);
    now_ms += TTT_READY_MS;
    CHECK(strcmp(drain(s), "211 LEFT_QUEUE\n") == 0);

    local_server_destroy(s);
}

static void test_local_server_draws(void)
{
    /* Five draws in a row: a level match that ends at the cap. */
    static const int DRAW[9] = { 0, 1, 2, 4, 3, 5, 7, 6, 8 };
    local_server *s = local_server_create(7);
    const char *out = "";
    char line[16];
    int round, i;

    now_ms = 0;
    send_line(s, "LOGIN bob");
    send_line(s, "JOIN");
    wait_for_match(s, 1);
    for (round = 1; round <= TTT_SET_MAX_ROUNDS; round++) {
        if (round > 1)
            send_line(s, "REMATCH");
        send_line(s, "READY");
        now_ms += TTT_GET_READY_MS;
        for (i = 0; i < 9; i++) {
            now_ms += 50;
            snprintf(line, sizeof line, "MOVE %d", DRAW[i]);
            out = send_line(s, line);
        }
        CHECK(strstr(out, "240 RESULT DRAW FULL 1200 +0\n") != NULL);
    }
    CHECK(strstr(out, "231 SET 0 0 5 1\n") != NULL);
    /* Nobody clicks after the last round: back in the queue anyway. */
    now_ms += TTT_ROUND_END_MS + TTT_REMATCH_MS;
    CHECK(strcmp(drain(s), "210 QUEUED\n") == 0);
    local_server_destroy(s);
}

/* ---- net_client: real sockets, over the loopback interface -------------------- */
/* A listening socket here plays the server. Discovery isn't covered: its
 * reply has to come from port 45454 while discover() blocks, which would need
 * a thread; check it by hand against ttt_server (see docs/). */

#define NC_WAIT_MS 5000   /* a refused connect can take ~2 s on Windows */

typedef struct {
    ttt_socket  listener, srv;   /* the fake server: listening, and the accepted connection */
    net_client *c;
    int         port;
} nc_pair;

/* A listening socket on 127.0.0.1, any free port. */
static ttt_socket nc_listen(int *port)
{
    struct sockaddr_in a;
    socklen_t len = sizeof a;
    ttt_socket s = socket(AF_INET, SOCK_STREAM, 0);

    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s == TTT_INVALID_SOCKET)
        return s;
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 4) != 0 ||
        getsockname(s, (struct sockaddr *)&a, &len) != 0) {
        ttt_socket_close(s);
        return TTT_INVALID_SOCKET;
    }
    *port = ntohs(a.sin_port);
    return s;
}

/* Polls until it returns something other than "nothing yet", or time is up. */
static int nc_poll(net_client *c, net_message *m)
{
    long long end = ttt_now_ms() + NC_WAIT_MS;
    int r;
    while ((r = net_client_poll(c, m)) == 0 && ttt_now_ms() < end)
        ;
    return r;
}

/* 1 if a short stretch of polling brings nothing at all. */
static int nc_quiet(net_client *c)
{
    net_message m;
    long long end = ttt_now_ms() + 200;
    while (ttt_now_ms() < end)
        if (net_client_poll(c, &m) != 0)
            return 0;
    return 1;
}

static int nc_wait_connected(net_client *c)
{
    net_message m;
    long long end = ttt_now_ms() + NC_WAIT_MS;
    while (!net_client_is_connected(c) && ttt_now_ms() < end)
        net_client_poll(c, &m);
    return net_client_is_connected(c);
}

/* Accepts one connection, or returns TTT_INVALID_SOCKET if none arrives in time. */
static ttt_socket nc_accept(ttt_socket listener)
{
    fd_set rd;
    struct timeval tv;

    tv.tv_sec = NC_WAIT_MS / 1000;
    tv.tv_usec = (NC_WAIT_MS % 1000) * 1000;
    FD_ZERO(&rd);
    FD_SET(listener, &rd);
    if (select((int)listener + 1, &rd, NULL, NULL, &tv) <= 0)
        return TTT_INVALID_SOCKET;
    return accept(listener, NULL, NULL);
}

/* Starts a client and a fake server joined to it. If first is set, that line
 * is queued right after connect(), before the connection is known to be up. */
static int nc_open(nc_pair *p, const char *first)
{
    memset(p, 0, sizeof *p);
    p->listener = p->srv = TTT_INVALID_SOCKET;
    p->c = net_client_create();
    if (!p->c)
        return 0;
    p->listener = nc_listen(&p->port);
    if (p->listener == TTT_INVALID_SOCKET || net_client_connect(p->c, "127.0.0.1", p->port) != 0)
        return 0;
    if (first)
        CHECK(net_client_send(p->c, first) == 0);
    p->srv = nc_accept(p->listener);
    return p->srv != TTT_INVALID_SOCKET && nc_wait_connected(p->c);
}

static void nc_close(nc_pair *p)
{
    if (p->srv != TTT_INVALID_SOCKET)
        ttt_socket_close(p->srv);
    if (p->listener != TTT_INVALID_SOCKET)
        ttt_socket_close(p->listener);
    net_client_destroy(p->c);
}

static void nc_srv_send(nc_pair *p, const char *s)
{
    send(p->srv, s, (int)strlen(s), 0);
}

/* Reads up to want bytes the client sent, polling so its queue gets flushed. */
static int nc_srv_read(nc_pair *p, char *buf, int want)
{
    net_message m;
    int got = 0;
    long long end = ttt_now_ms() + NC_WAIT_MS;

    while (got < want && ttt_now_ms() < end) {
        fd_set rd;
        struct timeval tv = { 0, 0 };
        net_client_poll(p->c, &m);
        FD_ZERO(&rd);
        FD_SET(p->srv, &rd);
        if (select((int)p->srv + 1, &rd, NULL, NULL, &tv) > 0) {
            int n = (int)recv(p->srv, buf + got, want - got, 0);
            if (n <= 0)
                break;
            got += n;
        }
    }
    buf[got] = '\0';
    return got;
}

static void test_net_client(void)
{
    static char big[2100];
    nc_pair p;
    net_message m;
    char buf[64];
    int i;

    CHECK(ttt_net_init() == 0);

    /* Bad arguments, and a client that never connected. */
    {
        net_client *c = net_client_create();
        char host[32];
        int port;

        CHECK(c != NULL);
        CHECK(net_client_connect(c, "not an address", TTT_DEFAULT_TCP_PORT) == -1);
        CHECK(net_client_connect(c, "127.0.0.1", 0) == -1);
        CHECK(net_client_connect(c, "127.0.0.1", 70000) == -1);
        CHECK(net_client_connect(c, NULL, TTT_DEFAULT_TCP_PORT) == -1);
        CHECK(net_client_send(c, "JOIN") == -1);     /* nowhere to send it */
        CHECK(net_client_poll(c, &m) == 0);          /* nothing yet, not a drop */
        CHECK(!net_client_is_connected(c));
        CHECK(net_client_discover(host, sizeof host, &port, 0) == -1);   /* no time to look */
        CHECK(net_client_discover(host, 4, &port, 100) == -1);           /* room for no address */
        CHECK(net_client_discover_start(c, 0) == -1);
        CHECK(net_client_discover_start(NULL, 100) == -1);
        CHECK(net_client_discover_poll(c, host, sizeof host, &port) == -1);
        CHECK(net_client_discover_start(c, 5000) == 0);
        net_client_discover_cancel(c);
        CHECK(net_client_discover_poll(c, host, sizeof host, &port) == -1);
        net_client_destroy(c);

        CHECK(net_client_host_is_valid("127.0.0.1"));
        CHECK(net_client_host_is_valid("192.168.1.42"));
        CHECK(net_client_host_is_valid("localhost"));
        CHECK(!net_client_host_is_valid(NULL));
        CHECK(!net_client_host_is_valid(""));
        CHECK(!net_client_host_is_valid("example.com"));
        CHECK(!net_client_host_is_valid("::1"));
        CHECK(!net_client_host_is_valid("999.0.0.1"));

        CHECK(net_client_send(NULL, "JOIN") == -1);
        CHECK(net_client_poll(NULL, &m) == 0);
        CHECK(!net_client_is_connected(NULL));
    }

    /* Receiving: CRLF, pieces, several lines at once, junk in between. */
    if (!nc_open(&p, NULL)) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    CHECK(net_client_is_connected(p.c));
    nc_srv_send(&p, "200 WELCOME bob 1200 0 0 0 0 0\r\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 200);
    CHECK(strcmp(m.text, "WELCOME bob 1200 0 0 0 0 0") == 0);
    CHECK(nc_quiet(p.c));

    nc_srv_send(&p, "230 BOARD ....X.... O 35");   /* half a line: nothing yet */
    CHECK(nc_quiet(p.c));
    nc_srv_send(&p, "00 5000\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 230);
    CHECK(strcmp(m.text, "BOARD ....X.... O 3500 5000") == 0);

    nc_srv_send(&p, "222 OPP_READY\n230 BOARD ......... X 5000 5000\n201 PONG\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 222 && strcmp(m.text, "OPP_READY") == 0);
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 230);
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 201 && strcmp(m.text, "PONG") == 0);
    CHECK(nc_quiet(p.c));

    /* Lines that aren't "<3-digit code> <text>" are skipped, not delivered. */
    nc_srv_send(&p, "hello\n\n999999 x\n12 short\n210 QUEUED\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 210 && strcmp(m.text, "QUEUED") == 0);
    CHECK(nc_quiet(p.c));

    /* A line longer than TTT_MAX_LINE is skipped, and so is one too long to
     * even buffer; the line after each still arrives. */
    memset(big, 'b', 300);
    memcpy(big, "230 ", 4);
    big[300] = '\0';
    nc_srv_send(&p, big);
    nc_srv_send(&p, "\n210 QUEUED\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 210);
    memset(big, 'a', 2000);
    big[2000] = '\0';
    nc_srv_send(&p, big);
    nc_srv_send(&p, "\n211 LEFT_QUEUE\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 211 && strcmp(m.text, "LEFT_QUEUE") == 0);
    CHECK(nc_quiet(p.c));

    /* Sending: each line gets its '\n'; one that's too long is refused. */
    CHECK(net_client_send(p.c, "MOVE 4") == 0);
    CHECK(nc_srv_read(&p, buf, 7) == 7 && strcmp(buf, "MOVE 4\n") == 0);
    CHECK(net_client_send(p.c, "READY") == 0 && net_client_send(p.c, "PING") == 0);
    CHECK(nc_srv_read(&p, buf, 11) == 11 && strcmp(buf, "READY\nPING\n") == 0);
    memset(big, 'x', 300);
    big[300] = '\0';
    CHECK(net_client_send(p.c, big) == -1);
    CHECK(net_client_send(p.c, NULL) == -1);
    nc_close(&p);

    /* A line queued before the connection is known to be up still goes out. */
    if (!nc_open(&p, "LOGIN bob")) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    CHECK(nc_srv_read(&p, buf, 10) == 10 && strcmp(buf, "LOGIN bob\n") == 0);
    nc_close(&p);

    /* The queue is bounded: when it's full, send says so instead of cutting a line. */
    if (!nc_open(&p, NULL)) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    memset(big, 'x', 100);
    big[100] = '\0';
    for (i = 0; i < 50; i++)
        if (net_client_send(p.c, big) != 0)
            break;
    CHECK(i > 0 && i < 50);
    nc_close(&p);

    /* A hard reset (SO_LINGER=0) must still deliver lines already buffered in
     * inbuf before reporting -1. */
    if (!nc_open(&p, NULL)) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    nc_srv_send(&p, "240 RESULT WIN LINE 1216 +16\n231 SET 1 0 0 0\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 240);   /* pulls both lines into inbuf */
    {
        struct linger lg = { 1, 0 };
        setsockopt(p.srv, SOL_SOCKET, SO_LINGER, (const char *)&lg, sizeof lg);
        ttt_socket_close(p.srv);
        p.srv = TTT_INVALID_SOCKET;
    }
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 231 && strcmp(m.text, "SET 1 0 0 0") == 0);
    CHECK(nc_poll(p.c, &m) == -1);
    nc_close(&p);

    /* The server hangs up: what it sent first is delivered, then one -1. Then
     * connecting again works (that's what the client does after a drop). */
    if (!nc_open(&p, NULL)) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    nc_srv_send(&p, "221 BYE\n");
    ttt_socket_close(p.srv);
    p.srv = TTT_INVALID_SOCKET;
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 221);
    CHECK(nc_poll(p.c, &m) == -1);
    CHECK(!net_client_is_connected(p.c));
    CHECK(net_client_poll(p.c, &m) == 0);        /* reported once */
    CHECK(net_client_send(p.c, "JOIN") == -1);

    CHECK(net_client_connect(p.c, "localhost", p.port) == 0);
    p.srv = nc_accept(p.listener);
    if (p.srv == TTT_INVALID_SOCKET || !nc_wait_connected(p.c)) {
        CHECK(0);
        nc_close(&p);
        goto done;
    }
    nc_srv_send(&p, "201 PONG\n");
    CHECK(nc_poll(p.c, &m) == 1 && m.code == 201);
    nc_close(&p);

    /* Nobody listening: the connect fails (at once, or when polled), never hangs. */
    {
        net_client *c = net_client_create();
        int port, r;
        ttt_socket l = nc_listen(&port);

        CHECK(c != NULL && l != TTT_INVALID_SOCKET);
        if (l != TTT_INVALID_SOCKET)
            ttt_socket_close(l);   /* the port is free again, and nobody answers on it */
        if (c && l != TTT_INVALID_SOCKET) {
            r = net_client_connect(c, "127.0.0.1", port);
            if (r == 0)
                CHECK(nc_poll(c, &m) == -1);
            CHECK(!net_client_is_connected(c));
        }
        net_client_destroy(c);
    }

done:
    ttt_net_shutdown();
}

int main(void)
{
    test_constants();
    test_parse_command();
    test_nick_is_valid();
    test_matchmaker();
    test_match();
    test_board_start();
    test_every_win_line();
    test_draw();
    test_illegal_moves();
    test_board_wire_form();
    test_round_clocks();
    test_round_timeout();
    test_round_endings();
    test_set();
    test_rating();
    test_players();
    test_local_server();
    test_local_server_draws();
    test_net_client();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
