#include "players.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>   /* MoveFileExA */
#endif

#include "rating.h"

/* A loaded rating outside this is corrupt: Elo never gets near either end. */
#define RATING_MIN 0
#define RATING_MAX 9999

/* Everyone in the loaded file or with a recorded round. Players are never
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

/* Reads one number from *s into *out and moves *s past it. 0 if there's no
 * number there, or it's outside [lo, hi] (strtol, unlike %d, reports overflow). */
static int read_int(char **s, long lo, long hi, int *out)
{
    char *end;
    long v;

    errno = 0;
    v = strtol(*s, &end, 10);
    if (end == *s || errno == ERANGE || v < lo || v > hi)
        return 0;
    *s = end;
    *out = (int)v;
    return 1;
}

int players_load(const char *path)
{
    char line[TTT_MAX_LINE];
    FILE *f;
    int full = 0;   /* a valid line didn't fit in the table */

    if (!path || !path[0])
        return 0;   /* in-memory only */
    f = fopen(path, "r");
    if (!f)
        /* No file yet is fine. Anything else (EACCES, EMFILE, a lock) must
         * not look like success: the caller would think it loaded, and the
         * next save would overwrite a file we never actually read. */
        return errno == ENOENT ? 0 : -1;

    while (fgets(line, sizeof line, f)) {
        char nick[TTT_MAX_LINE];
        player_stats v, *p;
        char *s;
        int n;
        size_t len = strlen(line);

        /* Longer than the buffer: drop the rest of it too, so its tail isn't
         * read as a line of its own. No valid line is that long anyway. */
        if (len > 0 && line[len - 1] != '\n' && !feof(f)) {
            int ch;
            while ((ch = fgetc(f)) != '\n' && ch != EOF)
                ;
            continue;
        }

        /* A nick, then six numbers in range, then nothing; else skip it. */
        if (sscanf(line, "%255s%n", nick, &n) != 1)
            continue;
        s = line + n;
        if (!read_int(&s, RATING_MIN, RATING_MAX, &v.rating) ||
            !read_int(&s, 0, INT_MAX, &v.wins) || !read_int(&s, 0, INT_MAX, &v.losses) ||
            !read_int(&s, 0, INT_MAX, &v.draws) || !read_int(&s, 0, INT_MAX, &v.streak) ||
            !read_int(&s, v.streak, INT_MAX, &v.best_streak))   /* best >= streak */
            continue;
        while (isspace((unsigned char)*s))
            s++;
        if (*s)
            continue;   /* something after the seventh field */
        if (!ttt_nick_is_valid(nick))
            continue;
        p = players_get_or_create(nick);
        if (!p) {
            full = 1;   /* saving now would drop this player: report it */
            continue;
        }
        strcpy(v.nick, p->nick);
        *p = v;
    }
    if (ferror(f) || full) {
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
    /* Windows' rename() won't replace a file; this does, in one step. */
    ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    ok = rename(tmp, path) == 0;
#endif
    if (!ok) {
        remove(tmp);
        goto done;
    }
    rc = 0;
done:
    free(tmp);
    return rc;
}
