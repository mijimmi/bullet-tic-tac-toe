#include "rating.h"

#include <math.h>

double ttt_rating_expected(int ra, int rb)
{
    return 1.0 / (1.0 + pow(10.0, (double)(rb - ra) / 400.0));
}

int ttt_rating_delta(int ra, int rb, double score_a)
{
    double d = TTT_RATING_K * (score_a - ttt_rating_expected(ra, rb));
    /* Round half away from zero, so a win and a loss move by the same amount. */
    return (int)(d < 0.0 ? -floor(-d + 0.5) : floor(d + 0.5));
}

void ttt_rating_update(int *ra, int *rb, double score_a)
{
    /* B's expected score is 1 - A's, so B moves by exactly -delta:
     * points only change hands, they're never made or lost. */
    int delta = ttt_rating_delta(*ra, *rb, score_a);
    *ra += delta;
    *rb -= delta;
}
