/*
 * rating.h - Elo-style matchmaking rating. See docs/ARCHITECTURE.md.
 */
#ifndef TTT_RATING_H
#define TTT_RATING_H

#define TTT_RATING_START 1200
#define TTT_RATING_K     32

/* Score from player A's point of view. */
#define TTT_SCORE_WIN  1.0
#define TTT_SCORE_DRAW 0.5
#define TTT_SCORE_LOSS 0.0

/* Probability that A beats B: 1 / (1 + 10^((rb - ra) / 400)). */
double ttt_rating_expected(int ra, int rb);

/* How many points A gains (negative: loses) from one game; B moves by
 * the opposite amount. */
int    ttt_rating_delta(int ra, int rb, double score_a);

/* Updates both ratings in place after one game. score_a is one of the
 * TTT_SCORE_* values. */
void   ttt_rating_update(int *ra, int *rb, double score_a);

#endif /* TTT_RATING_H */
