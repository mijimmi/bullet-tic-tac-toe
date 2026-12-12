/*
 * profile.h - the player's own stats, as the server reports them.
 *
 * Filled from 200 WELCOME (after LOGIN) and 250 STATS, and kept current
 * between games from 240 RESULT, so the queue screen can show them.
 * Plain C, no raylib, no sockets.
 */
#ifndef TTT_PROFILE_H
#define TTT_PROFILE_H

#include "net/net_client.h"

typedef struct {
    char nick[TTT_MAX_NICK + 1];
    int  rating, wins, losses, draws, streak, best_streak;
    int  known;     /* 0 until the server has sent our numbers */
} player_profile;

/* Forget everything (a new LOGIN as nick). */
void profile_reset(player_profile *p, const char *nick);

/* Updates p if msg carries our stats (200, 250 for our nick, 240).
 * Returns 1 if anything changed. */
int  profile_apply(player_profile *p, const net_message *msg);

#endif
