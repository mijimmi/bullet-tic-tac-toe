/*
 * set.h - the score of a match: up to TTT_SET_MAX_ROUNDS rounds against
 * the same foe, ending early once someone has TTT_SET_WINS_NEEDED wins.
 *
 * Kept per player pair, not per side: X and O change every round (the
 * coin flip picks them again), so "a" and "b" are the two players. A draw
 * uses up a round. There's no set winner to announce; ttt_set_leader is
 * there in case someone wants one later.
 */
#ifndef TTT_SET_H
#define TTT_SET_H

typedef struct {
    int wins_a, wins_b, draws;
} ttt_set;

void ttt_set_init(ttt_set *s);

/* Records a finished round: result_for_a is 1 (a won), -1 (b won) or 0 (draw). */
void ttt_set_record(ttt_set *s, int result_for_a);

int  ttt_set_rounds_played(const ttt_set *s);

/* 1 once no more rounds can be played: someone has TTT_SET_WINS_NEEDED
 * wins, or TTT_SET_MAX_ROUNDS rounds are done. */
int  ttt_set_over(const ttt_set *s);

/* 1 if a has more wins, -1 if b does, 0 if level. */
int  ttt_set_leader(const ttt_set *s);

#endif /* TTT_SET_H */
