/*
 * protocol.h - constants shared by server and client.
 *
 * This file and docs/PROTOCOL.md describe the same thing. If you change
 * one, change the other in the same pull request and tell the group.
 */
#ifndef TTT_PROTOCOL_H
#define TTT_PROTOCOL_H

#include <stddef.h>

/* ---- Versions, ports, limits ------------------------------------------ */

#define TTT_PROTOCOL_NAME     "TTT/1"
#define TTT_DISCOVERY_PORT    45454   /* UDP: client broadcasts here      */
#define TTT_DEFAULT_TCP_PORT  45455   /* TCP: game connection             */

#define TTT_MAX_LINE          256     /* bytes per line, including '\n'   */
#define TTT_MAX_NICK          16      /* characters, [A-Za-z0-9_-]        */
#define TTT_MAX_CLIENTS       64

/* ---- Bullet-time settings (server is authoritative) -------------------- */

#define TTT_CLOCK_MS          5000    /* each player's clock per round:
                                         5 s for the whole round, nothing
                                         added back after a move          */
#define TTT_READY_MS          10000   /* after 220 MATCH, both must send
                                         READY within this or the match is
                                         called off                       */
#define TTT_GET_READY_MS      1250    /* after both READY the first 230
                                         BOARD comes at once, but X's
                                         clock only starts this much later
                                         (moves before then: 403)         */
#define TTT_ROUND_END_MS      1500    /* after 240 RESULT the final board
                                         shows this long, then the
                                         rematch choice opens             */
#define TTT_REMATCH_MS        10000   /* then both have this long to send
                                         REMATCH (or LEAVE)               */

/* ---- Match: a set of rounds against the same foe ----------------------- */

#define TTT_SET_MAX_ROUNDS    5       /* at most this many rounds         */
#define TTT_SET_WINS_NEEDED   3       /* ...or until someone wins this many */

/* ---- Discovery messages (UDP, one datagram each) ----------------------- */

/* client -> broadcast:  "DISCOVER TTT/1"                                   */
/* server -> client:     "SERVER TTT/1 <tcp_port> <server_name>"            */
#define TTT_DISCOVER_MSG      "DISCOVER " TTT_PROTOCOL_NAME
#define TTT_SERVER_PREFIX     "SERVER "   TTT_PROTOCOL_NAME

/* ---- Client -> server commands ----------------------------------------- */

typedef enum {
    TTT_CMD_UNKNOWN = 0,
    TTT_CMD_LOGIN,   /* LOGIN <nick>                                      */
    TTT_CMD_JOIN,    /* JOIN            enter the matchmaking queue       */
    TTT_CMD_LEAVE,   /* LEAVE           leave the queue (stop auto-queue) */
    TTT_CMD_MOVE,    /* MOVE <cell>     cell is 0..8, row-major           */
    TTT_CMD_READY,   /* READY           accept the match you were paired in */
    TTT_CMD_REMATCH, /* REMATCH         play another round with this foe  */
    TTT_CMD_STATS,   /* STATS [nick]                                      */
    TTT_CMD_PING,    /* PING                                              */
    TTT_CMD_QUIT     /* QUIT                                              */
} ttt_command;

/* ---- Server reply codes ------------------------------------------------ */
/* 2xx = OK / event, 4xx = client did something wrong, 5xx = server fault. */

typedef enum {
    TTT_OK_WELCOME       = 200, /* 200 WELCOME <nick> <rating> <w> <l> <d>
                                            <streak> <best_streak>         */
    TTT_OK_PONG          = 201, /* 201 PONG                                */
    TTT_OK_QUEUED        = 210, /* 210 QUEUED                              */
    TTT_OK_LEFT_QUEUE    = 211, /* 211 LEFT_QUEUE                          */
    TTT_OK_BYE           = 221, /* 221 BYE                                 */
    TTT_EV_MATCH         = 220, /* 220 MATCH <X|O> <opp> <opp_rating> <ms>
                                            [<round>]  (no round = 1)      */
    TTT_EV_OPP_READY     = 222, /* 222 OPP_READY                           */
    TTT_EV_OPP_REMATCH   = 223, /* 223 OPP_REMATCH                         */
    TTT_EV_BOARD         = 230, /* 230 BOARD <cells> <turn> <x_ms> <o_ms>  */
    TTT_EV_RESULT        = 240, /* 240 RESULT <WIN|LOSS|DRAW> <reason>
                                            <new_rating> <delta>           */
    TTT_EV_SET           = 231, /* 231 SET <your_wins> <opp_wins> <draws>
                                          <over 0|1>  (after each RESULT)  */
    TTT_OK_STATS         = 250, /* 250 STATS <nick> <rating> <w> <l> <d>
                                            <streak> <best_streak>         */

    TTT_ERR_BAD_COMMAND  = 400,
    TTT_ERR_NOT_LOGGED_IN= 401,
    TTT_ERR_WRONG_STATE  = 403,
    TTT_ERR_NOT_YOUR_TURN= 405,
    TTT_ERR_CELL_TAKEN   = 406,
    TTT_ERR_BAD_CELL     = 407,
    TTT_ERR_NICK_TAKEN   = 409,
    TTT_ERR_BAD_NICK     = 410,
    TTT_ERR_LINE_TOO_LONG= 413,
    TTT_ERR_SERVER       = 500
} ttt_status;

/* ---- Connection state, as tracked by the server ------------------------ */

typedef enum {
    TTT_STATE_CONNECTED = 0, /* TCP open, no LOGIN yet                     */
    TTT_STATE_LOBBY,         /* logged in, not queued                      */
    TTT_STATE_WAITING,       /* in the matchmaking queue                   */
    TTT_STATE_MATCHED,       /* paired, waiting for both READY             */
    TTT_STATE_IN_GAME,       /* playing a round                            */
    TTT_STATE_ROUND_OVER     /* a round ended: waiting for REMATCH/LEAVE   */
} ttt_conn_state;

/* ---- Helpers (implemented in protocol.c) ------------------------------- */

/* Parse one line (without '\n') into a command. Copies the argument (if
 * any) into arg. Returns TTT_CMD_UNKNOWN if the line is not a command. */
ttt_command ttt_parse_command(const char *line, char *arg, size_t arg_len);

/* Returns the keyword for a command, e.g. TTT_CMD_LOGIN -> "LOGIN". */
const char *ttt_command_name(ttt_command cmd);

/* Returns 1 if nick is 1..TTT_MAX_NICK chars of [A-Za-z0-9_-], else 0. */
int ttt_nick_is_valid(const char *nick);

#endif /* TTT_PROTOCOL_H */
