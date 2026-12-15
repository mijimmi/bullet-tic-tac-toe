/*
 * players.h - per-nickname stats (rating, wins, losses, draws).
 *
 * The nickname is the identity; there are no passwords. Stats live in
 * memory and are saved to a text file after every game, one line each:
 *     <nick> <rating> <wins> <losses> <draws> <streak> <best_streak>
 * A NULL or empty path keeps them in memory only (lost on restart).
 */
#ifndef TTT_PLAYERS_H
#define TTT_PLAYERS_H

#include "protocol.h"

#define TTT_MAX_PLAYERS 1024   /* distinct nicknames remembered */

typedef struct {
    char nick[TTT_MAX_NICK + 1];
    int  rating;
    int  wins, losses, draws;
    int  streak;       /* current win streak, reset on loss/draw */
    int  best_streak;
} player_stats;

/* Loading adds to (or overwrites) what's in memory; bad lines are skipped.
 * Both return 0 on success (a missing file is fine) and -1 on an I/O error.
 * Load also returns -1 if the file has more players than the table holds. */
int           players_load(const char *path);
int           players_save(const char *path);

/* NULL if nick is invalid or (get_or_create) the table is full. New players
 * start at TTT_RATING_START with everything else 0. Create only to record a
 * round; just looking someone up (LOGIN, STATS) uses players_find. */
player_stats *players_get_or_create(const char *nick);
player_stats *players_find(const char *nick);

/* One round between a and b is over: updates both ratings (rating.h), W/L/D
 * and streaks. score_a is a TTT_SCORE_* value from a's side. Returns a's
 * rating change; b's is the negative. */
int           players_record_round(player_stats *a, player_stats *b, double score_a);

#endif
