#include "net/profile.h"

#include <stdio.h>
#include <string.h>

void profile_reset(player_profile *p, const char *nick)
{
    memset(p, 0, sizeof *p);
    strncpy(p->nick, nick, TTT_MAX_NICK);
}

/* "<KEYWORD> <nick> <rating> <w> <l> <d> <streak> <best_streak>" */
static int read_stats(player_profile *p, const char *text, const char *keyword)
{
    char word[16], nick[TTT_MAX_NICK + 1];
    player_profile q = *p;
    if (sscanf(text, "%15s %16s %d %d %d %d %d %d", word, nick, &q.rating, &q.wins, &q.losses,
               &q.draws, &q.streak, &q.best_streak) != 8 || strcmp(word, keyword) != 0)
        return 0;
    if (p->nick[0] && strcmp(nick, p->nick) != 0)
        return 0;   /* STATS about someone else */
    strncpy(q.nick, nick, TTT_MAX_NICK);
    q.known = 1;
    *p = q;
    return 1;
}

int profile_apply(player_profile *p, const net_message *msg)
{
    switch (msg->code) {
    case TTT_OK_WELCOME:
        return read_stats(p, msg->text, "WELCOME");
    case TTT_OK_STATS:
        return read_stats(p, msg->text, "STATS");
    case TTT_EV_RESULT: {
        /* "RESULT <WIN|LOSS|DRAW> <reason> <new_rating> <delta>" */
        char word[16], outcome[8], reason[16];
        int rating, delta;
        if (sscanf(msg->text, "%15s %7s %15s %d %d", word, outcome, reason, &rating, &delta) != 5)
            return 0;
        p->rating = rating;
        if (strcmp(outcome, "WIN") == 0) {
            p->wins++;
            p->streak++;
            if (p->streak > p->best_streak)
                p->best_streak = p->streak;
        } else if (strcmp(outcome, "LOSS") == 0) {
            p->losses++;
            p->streak = 0;
        } else {
            p->draws++;
            p->streak = 0;   /* a draw ends a win streak too */
        }
        return 1;
    }
    default:
        return 0;
    }
}
