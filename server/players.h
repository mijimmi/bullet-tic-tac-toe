/*
 * players.h - per-nickname stats (rating, wins, losses, draws).
 *
 * The nickname is the identity; there are no passwords. Stats live in
 * memory and are saved to a text file after every game, one line each:
 *     <nick> <rating> <wins> <losses> <draws> <streak> <best_streak>
 */
#ifndef TTT_PLAYERS_H
#define TTT_PLAYERS_H

#include "protocol.h"

typedef struct {
    char nick[TTT_MAX_NICK + 1];
    int  rating;
    int  wins, losses, draws;
    int  streak;       /* current win streak, reset on loss/draw */
    int  best_streak;
} player_stats;

int           players_load(const char *path);   /* 0 ok, missing file ok */
int           players_save(const char *path);
player_stats *players_get_or_create(const char *nick);
player_stats *players_find(const char *nick);

#endif
