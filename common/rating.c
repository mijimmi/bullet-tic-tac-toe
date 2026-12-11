#include "rating.h"

double ttt_rating_expected(int ra, int rb)
{
    /* TODO(matchmaking): implement the Elo expected-score formula. */
    (void)ra; (void)rb;
    return 0.5;
}

void ttt_rating_update(int *ra, int *rb, double score_a)
{
    /* TODO(matchmaking): new = old + K * (score - expected), for both. */
    (void)ra; (void)rb; (void)score_a;
}
