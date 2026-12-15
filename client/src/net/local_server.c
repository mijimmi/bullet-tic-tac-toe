/* Do NOT include raylib.h in this file: it's plain C, also built into the tests. */
#include "net/local_server.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "protocol.h"
#include "rating.h"
#include "round.h"
#include "set.h"

#define MAX_PLAYERS 16
#define MAX_OUT 32

typedef struct {
    char nick[TTT_MAX_NICK + 1];
    int rating, wins, losses, draws, streak, best_streak;
} record;

struct local_server {
    ttt_conn_state state;
    int you, foe; /* indexes into players; you = -1 before LOGIN */
    record players[MAX_PLAYERS];
    int player_n;
    unsigned rng;

    long long deadline; /* WAITING: pair then; MATCHED / ROUND_OVER: give up then */
    char you_side;      /* 'X' or 'O' this round */
    int round_no;       /* 1.. within the match */
    ttt_round round;
    ttt_set set; /* a = you, b = the foe */

    local_foe foe_mode;
    long long foe_at;          /* when the foe acts (0: nothing planned) */
    int you_rematch, foe_rematch;

    net_message out[MAX_OUT];
    int out_head, out_n;
};

/* ---- Helpers --------------------------------------------------------------- */

static void reply(local_server *s, int code, const char *fmt, ...)
{
    net_message *m;
    va_list ap;
    if (s->out_n == MAX_OUT)
        return; /* can't happen in practice: the client drains every frame */
    m = &s->out[(s->out_head + s->out_n++) % MAX_OUT];
    m->code = code;
    va_start(ap, fmt);
    vsnprintf(m->text, sizeof m->text, fmt, ap);
    va_end(ap);
}

static unsigned next_rand(local_server *s)
{
    s->rng = s->rng * 1103515245u + 12345u;
    return (s->rng >> 16) & 0x7FFF;
}

static int find_player(local_server *s, const char *nick)
{
    int i;
    for (i = 0; i < s->player_n; i++)
        if (strcmp(s->players[i].nick, nick) == 0)
            return i;
    return -1;
}

static int get_or_create(local_server *s, const char *nick)
{
    int i = find_player(s, nick);
    if (i >= 0 || s->player_n == MAX_PLAYERS)
        return i;
    i = s->player_n++;
    memset(&s->players[i], 0, sizeof s->players[i]);
    strncpy(s->players[i].nick, nick, TTT_MAX_NICK);
    s->players[i].rating = TTT_RATING_START;
    return i;
}

static void send_stats(local_server *s, int code, const char *word, const record *p)
{
    reply(s, code, "%s %s %d %d %d %d %d %d", word, p->nick, p->rating, p->wins, p->losses,
          p->draws, p->streak, p->best_streak);
}

static int nick_ok(const char *nick)
{
    size_t i, n = strlen(nick);
    if (n < 1 || n > TTT_MAX_NICK)
        return 0;
    for (i = 0; i < n; i++) {
        char c = nick[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

/* Splits "KEYWORD [arg]" using the protocol's own command names. */
static ttt_command parse(const char *line, char *arg, size_t arg_len)
{
    char word[16] = "";
    int cmd;
    const char *sp = strchr(line, ' ');
    size_t wl = sp ? (size_t)(sp - line) : strlen(line);

    arg[0] = '\0';
    if (wl == 0 || wl >= sizeof word)
        return TTT_CMD_UNKNOWN;
    memcpy(word, line, wl);
    word[wl] = '\0';
    if (sp) {
        strncpy(arg, sp + 1, arg_len - 1);
        arg[arg_len - 1] = '\0';
    }
    for (cmd = TTT_CMD_LOGIN; cmd <= TTT_CMD_QUIT; cmd++)
        if (strcmp(word, ttt_command_name((ttt_command)cmd)) == 0)
            return (ttt_command)cmd;
    return TTT_CMD_UNKNOWN;
}

/* ---- Match flow ------------------------------------------------------------ */

/* Pairs you with the foe for round s->round_no: a fresh coin flip for sides. */
static void send_match(local_server *s, long long now_ms)
{
    s->you_side = (next_rand(s) & 1) ? 'X' : 'O';
    s->state = TTT_STATE_MATCHED;
    s->deadline = now_ms + TTT_READY_MS;
    reply(s, TTT_EV_MATCH, "MATCH %c %s %d %d %d", s->you_side, s->players[s->foe].nick,
          s->players[s->foe].rating, TTT_CLOCK_MS, s->round_no);
}

static void requeue(local_server *s, long long now_ms)
{
    s->state = TTT_STATE_WAITING;
    s->deadline = now_ms + LOCAL_MATCH_DELAY_MS;
    reply(s, TTT_OK_QUEUED, "QUEUED");
}

static void send_board(local_server *s, long long now_ms)
{
    char cells[TTT_BOARD_CELLS + 1];
    ttt_board_to_string(&s->round.board, cells);
    reply(s, TTT_EV_BOARD, "BOARD %s %c %lld %lld", cells, ttt_round_turn_char(&s->round),
          ttt_round_ms_left(&s->round, TTT_X, now_ms), ttt_round_ms_left(&s->round, TTT_O, now_ms));
}

static void apply_result(record *p, int result)
{
    if (result > 0) {
        p->wins++;
        if (++p->streak > p->best_streak)
            p->best_streak = p->streak;
    } else {
        if (result < 0)
            p->losses++;
        else
            p->draws++;
        p->streak = 0; /* a draw ends a win streak too */
    }
}

/* The round just ended: stats, then BOARD, RESULT and SET. */
static void end_round(local_server *s, long long now_ms)
{
    static const char *const REASONS[] = {"-", "LINE", "FULL", "TIMEOUT", "FORFEIT"};
    record *you = &s->players[s->you], *foe = &s->players[s->foe];
    int result =
        s->round.winner == TTT_EMPTY ? 0 : (s->round.winner == (ttt_mark)s->you_side ? 1 : -1);
    int delta = ttt_rating_delta(you->rating, foe->rating,
                                 result > 0 ? TTT_SCORE_WIN
                                            : (result < 0 ? TTT_SCORE_LOSS : TTT_SCORE_DRAW));

    you->rating += delta;
    foe->rating -= delta;
    apply_result(you, result);
    apply_result(foe, -result);
    ttt_set_record(&s->set, result);

    send_board(s, now_ms);
    reply(s, TTT_EV_RESULT, "RESULT %s %s %d %+d",
          result > 0 ? "WIN" : (result < 0 ? "LOSS" : "DRAW"), REASONS[s->round.end], you->rating,
          delta);
    reply(s, TTT_EV_SET, "SET %d %d %d %d", s->set.wins_a, s->set.wins_b, s->set.draws,
          ttt_set_over(&s->set));

    s->state = TTT_STATE_ROUND_OVER;
    s->deadline = now_ms + TTT_ROUND_END_MS + TTT_REMATCH_MS;
    s->foe_at = s->foe_mode == LOCAL_FOE_SLOW || s->foe_mode == LOCAL_FOE_LEAVES
                    ? now_ms + TTT_ROUND_END_MS + LOCAL_FOE_THINK_MS
                    : 0;
    s->you_rematch = s->foe_rematch = 0;
}

static void start_rematch(local_server *s, long long now_ms)
{
    s->round_no++;
    send_match(s, now_ms);
}

/* ---- Public ---------------------------------------------------------------- */

local_server *local_server_create(unsigned seed)
{
    local_server *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->state = TTT_STATE_CONNECTED;
    s->you = -1;
    s->rng = seed ? seed : 0x7417u;
    s->foe = get_or_create(s, LOCAL_FOE_NICK);
    return s;
}

void local_server_set_foe(local_server *s, local_foe mode)
{
    if (s)
        s->foe_mode = mode;
}

void local_server_destroy(local_server *s)
{
    free(s);
}

void local_server_send(local_server *s, const char *line, long long now_ms)
{
    char arg[TTT_MAX_LINE];
    ttt_command cmd = parse(line, arg, sizeof arg);

    if (cmd == TTT_CMD_UNKNOWN) {
        reply(s, TTT_ERR_BAD_COMMAND, "BAD_COMMAND");
        return;
    }
    if (cmd == TTT_CMD_PING) {
        reply(s, TTT_OK_PONG, "PONG");
        return;
    }
    if (cmd == TTT_CMD_QUIT) {
        reply(s, TTT_OK_BYE, "BYE");
        return;
    }
    if (cmd != TTT_CMD_LOGIN && s->you < 0) {
        reply(s, TTT_ERR_NOT_LOGGED_IN, "NOT_LOGGED_IN");
        return;
    }

    switch (cmd) {
    case TTT_CMD_LOGIN:
        /* The real server takes LOGIN once per connection; here there's no
         * connection to drop, so a new name is accepted from the lobby. */
        if (s->state != TTT_STATE_CONNECTED && s->state != TTT_STATE_LOBBY)
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        else if (!nick_ok(arg))
            reply(s, TTT_ERR_BAD_NICK, "BAD_NICK");
        else if (strcmp(arg, LOCAL_FOE_NICK) == 0)
            reply(s, TTT_ERR_NICK_TAKEN, "NICK_TAKEN");
        else if ((s->you = get_or_create(s, arg)) < 0)
            reply(s, TTT_ERR_SERVER, "SERVER_ERROR");
        else {
            s->state = TTT_STATE_LOBBY;
            send_stats(s, TTT_OK_WELCOME, "WELCOME", &s->players[s->you]);
        }
        break;

    case TTT_CMD_JOIN:
        if (s->state != TTT_STATE_LOBBY) {
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
            break;
        }
        requeue(s, now_ms);
        break;

    case TTT_CMD_LEAVE:
        if (s->state == TTT_STATE_WAITING) {
            s->state = TTT_STATE_LOBBY;
            reply(s, TTT_OK_LEFT_QUEUE, "LEFT_QUEUE");
        } else if (s->state == TTT_STATE_ROUND_OVER) {
            requeue(s, now_ms); /* FIND NEW FOE: both back in the queue */
        } else {
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        }
        break;

    case TTT_CMD_READY:
        if (s->state != TTT_STATE_MATCHED) {
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
            break;
        }
        reply(s, TTT_EV_OPP_READY, "OPP_READY"); /* the foe is you too */
        /* A moment to get ready: X's clock starts TTT_GET_READY_MS from now. */
        ttt_round_start(&s->round, TTT_CLOCK_MS, now_ms + TTT_GET_READY_MS);
        s->state = TTT_STATE_IN_GAME;
        s->foe_at = s->foe_mode == LOCAL_FOE_DROPS ? now_ms + TTT_GET_READY_MS + LOCAL_FOE_THINK_MS : 0;
        send_board(s, now_ms);
        break;

    case TTT_CMD_MOVE: {
        char *end;
        long cell = strtol(arg, &end, 10);
        ttt_move_result res;

        /* Not in a game, or still in the get-ready moment (the clock
         * hasn't started: its start is still ahead). */
        if (s->state != TTT_STATE_IN_GAME || now_ms < s->round.turn_started_ms) {
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
            break;
        }
        if (arg[0] == '\0' || *end != '\0') {
            reply(s, TTT_ERR_BAD_CELL, "BAD_CELL");
            break;
        }
        /* One person plays both sides: the move is for whoever is to move. */
        res = ttt_round_move(&s->round, s->round.board.turn, (int)cell, now_ms);
        if (res == TTT_MOVE_BAD_CELL)
            reply(s, TTT_ERR_BAD_CELL, "BAD_CELL");
        else if (res == TTT_MOVE_CELL_TAKEN)
            reply(s, TTT_ERR_CELL_TAKEN, "CELL_TAKEN");
        else if (s->round.end != TTT_END_NONE)
            end_round(s, now_ms); /* a line, a full board, or out of time */
        else
            send_board(s, now_ms);
        break;
    }

    case TTT_CMD_REMATCH:
        if (s->state != TTT_STATE_ROUND_OVER || ttt_set_over(&s->set)) {
            reply(s, TTT_ERR_WRONG_STATE, "WRONG_STATE");
            break;
        }
        if (s->foe_mode == LOCAL_FOE_SLOW || s->foe_mode == LOCAL_FOE_LEAVES) {
            s->you_rematch = 1;   /* the foe answers in its own time */
            if (s->foe_rematch)
                start_rematch(s, now_ms);
            break;
        }
        reply(s, TTT_EV_OPP_REMATCH, "OPP_REMATCH"); /* the foe agrees: it's you */
        start_rematch(s, now_ms);
        break;

    case TTT_CMD_STATS: {
        int i = find_player(s, arg[0] ? arg : s->players[s->you].nick);
        if (i < 0)
            reply(s, TTT_ERR_BAD_NICK, "BAD_NICK");
        else
            send_stats(s, TTT_OK_STATS, "STATS", &s->players[i]);
        break;
    }

    default:
        reply(s, TTT_ERR_BAD_COMMAND, "BAD_COMMAND");
        break;
    }
}

/* Timers: pairing, the ready check, the clocks, the rematch window. */
static void tick(local_server *s, long long now_ms)
{
    switch (s->state) {
    case TTT_STATE_WAITING:
        if (now_ms >= s->deadline) {
            ttt_set_init(&s->set);
            s->round_no = 1;
            send_match(s, now_ms);
        }
        break;
    case TTT_STATE_MATCHED:
        if (now_ms >= s->deadline) {
            /* Nobody readied (one click is both): you're out, back to the lobby. */
            s->state = TTT_STATE_LOBBY;
            reply(s, TTT_OK_LEFT_QUEUE, "LEFT_QUEUE");
        }
        break;
    case TTT_STATE_IN_GAME:
        if (s->foe_at && now_ms >= s->foe_at) {
            /* The foe dropped: you win by FORFEIT and the match ends. */
            s->foe_at = 0;
            ttt_round_forfeit(&s->round, (ttt_mark)(s->you_side == 'X' ? 'O' : 'X'), now_ms);
            end_round(s, now_ms);
            s->foe_at = 0;
            requeue(s, now_ms);
        } else if (ttt_round_tick(&s->round, now_ms)) {
            end_round(s, now_ms);
        }
        break;
    case TTT_STATE_ROUND_OVER:
        if (s->foe_at && now_ms >= s->foe_at) {
            s->foe_at = 0;
            if (s->foe_mode == LOCAL_FOE_LEAVES) {
                requeue(s, now_ms);   /* the foe picked FIND NEW FOE: both back in line */
                break;
            }
            if (!ttt_set_over(&s->set)) {
                s->foe_rematch = 1;
                reply(s, TTT_EV_OPP_REMATCH, "OPP_REMATCH");
                if (s->you_rematch)
                    start_rematch(s, now_ms);
                break;
            }
        }
        if (now_ms >= s->deadline) {
            if (ttt_set_over(&s->set) || s->you_rematch) {
                requeue(s, now_ms); /* last round, or you asked and the foe didn't answer */
            } else {
                s->state = TTT_STATE_LOBBY; /* didn't choose: out, to the title */
                reply(s, TTT_OK_LEFT_QUEUE, "LEFT_QUEUE");
            }
        }
        break;
    default:
        break;
    }
}

int local_server_poll(local_server *s, net_message *out, long long now_ms)
{
    if (!s)
        return 0;
    if (s->out_n == 0)
        tick(s, now_ms);
    if (s->out_n == 0)
        return 0;
    *out = s->out[s->out_head];
    s->out_head = (s->out_head + 1) % MAX_OUT;
    s->out_n--;
    return 1;
}
