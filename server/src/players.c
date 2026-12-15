#include "players.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rating.h"

/* Every nickname seen since startup (or in the loaded file). Players are never
 * removed, so a pointer handed out stays valid for the server's lifetime. */
static player_stats players[TTT_MAX_PLAYERS];
static int          player_n;

player_stats *players_find(const char *nick)
{
    int i;
    if (!nick)
        return NULL;
    for (i = 0; i < player_n; i++)
        if (strcmp(players[i].nick, nick) == 0)
            return &players[i];
    return NULL;
}

player_stats *players_get_or_create(const char *nick)
{
    player_stats *p = players_find(nick);
    if (p || !nick || !ttt_nick_is_valid(nick) || player_n == TTT_MAX_PLAYERS)
        return p;
    p = &players[player_n++];
    memset(p, 0, sizeof *p);
    strcpy(p->nick, nick);   /* fits: ttt_nick_is_valid checked the length */
    p->rating = TTT_RATING_START;
    return p;
}

/* Win: +1 to the streak. Loss or draw: the streak ends. */
static void apply_result(player_stats *p, int result)
{
    if (result > 0) {
        p->wins++;
        if (++p->streak > p->best_streak)
            p->best_streak = p->streak;
        return;
    }
    if (result < 0)
        p->losses++;
    else
        p->draws++;
    p->streak = 0;
}

int players_record_round(player_stats *a, player_stats *b, double score_a)
{
    int result, delta;

    if (!a || !b)
        return 0;
    result = score_a > TTT_SCORE_DRAW ? 1 : (score_a < TTT_SCORE_DRAW ? -1 : 0);
    delta = ttt_rating_delta(a->rating, b->rating, score_a);

    a->rating += delta;
    b->rating -= delta;
    apply_result(a, result);
    apply_result(b, -result);
    return delta;
}

int players_load(const char *path)
{
    char line[TTT_MAX_LINE];
    FILE *f;

    if (!path || !path[0])
        return 0;   /* in-memory only */
    f = fopen(path, "r");
    if (!f)
        return 0;   /* first run: no file yet */

    while (fgets(line, sizeof line, f)) {
        char nick[TTT_MAX_LINE];
        player_stats v, *p;
        char extra;
        size_t len = strlen(line);

        /* Longer than the buffer: drop the rest of it too, so its tail isn't
         * read as a line of its own. No valid line is that long anyway. */
        if (len > 0 && line[len - 1] != '\n' && !feof(f)) {
            int ch;
            while ((ch = fgetc(f)) != '\n' && ch != EOF)
                ;
            continue;
        }

        /* Exactly seven fields, sane numbers, a valid nick; else skip it. */
        if (sscanf(line, "%255s %d %d %d %d %d %d %c", nick, &v.rating, &v.wins, &v.losses,
                   &v.draws, &v.streak, &v.best_streak, &extra) != 7)
            continue;
        if (v.wins < 0 || v.losses < 0 || v.draws < 0 || v.streak < 0 ||
            v.best_streak < v.streak)
            continue;
        p = players_get_or_create(nick);
        if (!p)
            continue;   /* bad nick, or the table is full */
        strcpy(v.nick, p->nick);
        *p = v;
    }
    if (ferror(f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

int players_save(const char *path)
{
    char *tmp;
    FILE *f;
    int i, ok, rc = -1;

    if (!path || !path[0])
        return 0;   /* in-memory only */

    /* Write a temporary file and swap it in, so a crash mid-write can't
     * leave a half-written stats file behind. */
    tmp = malloc(strlen(path) + sizeof ".tmp");
    if (!tmp)
        return -1;
    strcpy(tmp, path);
    strcat(tmp, ".tmp");
    f = fopen(tmp, "w");
    if (!f)
        goto done;
    for (i = 0; i < player_n; i++) {
        const player_stats *p = &players[i];
        fprintf(f, "%s %d %d %d %d %d %d\n", p->nick, p->rating, p->wins, p->losses, p->draws,
                p->streak, p->best_streak);
    }
    ok = !ferror(f);
    if (fclose(f) != 0)
        ok = 0;
    if (!ok) {
        remove(tmp);
        goto done;
    }
#ifdef _WIN32
    remove(path);   /* Windows' rename() won't replace an existing file */
#endif
    if (rename(tmp, path) != 0) {
        remove(tmp);
        goto done;
    }
    rc = 0;
done:
    free(tmp);
    return rc;
}
