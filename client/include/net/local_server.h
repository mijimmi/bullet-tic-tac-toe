/*
 * local_server.h - a stand-in for ttt_server inside the client, for
 * `ttt_client --local`: one screen, one person playing both sides.
 *
 * It speaks the real protocol (docs/PROTOCOL.md). The client sends it the
 * same lines it would send the server (LOGIN, JOIN, READY, MOVE <cell>,
 * REMATCH, LEAVE, STATS <nick>, PING) and polls the same replies out of it
 * (200, 210, 211, 220, 222, 223, 230, 231, 240, 250, 4xx), so the scenes
 * can't tell it apart from the network and nothing in them changes when
 * the real server takes over.
 *
 * What it fakes, since there is only one person:
 *   - the foe is always "Rival", found ~2.5 s after JOIN;
 *   - one READY or REMATCH counts for both players (the foe's 222 / 223
 *     comes straight back);
 *   - MOVE plays for whichever side is to move.
 * local_server_set_foe makes the foe slower, or leave, or drop, instead
 * (to try the waiting and disconnect screens).
 * Stats are kept per nickname for as long as the program runs.
 *
 * Plain C, no raylib, no sockets. The caller passes the time in (ms), so
 * tests can run it without waiting.
 */
#ifndef TTT_LOCAL_SERVER_H
#define TTT_LOCAL_SERVER_H

#include "net/net_client.h"

#define LOCAL_FOE_NICK      "Rival"
#define LOCAL_MATCH_DELAY_MS 2500   /* JOIN -> "found" a foe */

typedef struct local_server local_server;

/* How the foe behaves. */
typedef enum {
    LOCAL_FOE_INSTANT = 0, /* accepts a rematch the moment you do */
    LOCAL_FOE_SLOW,        /* accepts a rematch LOCAL_FOE_THINK_MS into the choice */
    LOCAL_FOE_LEAVES,      /* picks FIND NEW FOE LOCAL_FOE_THINK_MS into the choice */
    LOCAL_FOE_DROPS        /* disconnects LOCAL_FOE_THINK_MS into a round: you win by FORFEIT */
} local_foe;
#define LOCAL_FOE_THINK_MS 3000

void local_server_set_foe(local_server *s, local_foe mode);

/* seed picks the coin flips (0 is fine). */
local_server *local_server_create(unsigned seed);
void          local_server_destroy(local_server *s);

/* One line from the client, without '\n', e.g. "MOVE 4". */
void local_server_send(local_server *s, const char *line, long long now_ms);

/* Runs the clocks and timers, then hands out one reply. Returns 1 and
 * fills out while there are replies (call until 0), like net_client_poll. */
int  local_server_poll(local_server *s, net_message *out, long long now_ms);

#endif
