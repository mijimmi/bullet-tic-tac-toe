#include "players.h"

int players_load(const char *path)
{
    /* TODO(stats): read the file if it exists. */
    (void)path;
    return 0;
}

int players_save(const char *path)
{
    /* TODO(stats): write every player, one per line. */
    (void)path;
    return 0;
}

player_stats *players_get_or_create(const char *nick)
{
    /* TODO(stats): new players start at TTT_RATING_START. */
    (void)nick;
    return 0;
}

player_stats *players_find(const char *nick)
{
    (void)nick;
    return 0;
}
