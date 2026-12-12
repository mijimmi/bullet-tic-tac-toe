#include "set.h"

#include "protocol.h"

void ttt_set_init(ttt_set *s)
{
    s->wins_a = s->wins_b = s->draws = 0;
}

void ttt_set_record(ttt_set *s, int result_for_a)
{
    if (ttt_set_over(s))
        return;
    if (result_for_a > 0)
        s->wins_a++;
    else if (result_for_a < 0)
        s->wins_b++;
    else
        s->draws++;
}

int ttt_set_rounds_played(const ttt_set *s)
{
    return s->wins_a + s->wins_b + s->draws;
}

int ttt_set_over(const ttt_set *s)
{
    return s->wins_a >= TTT_SET_WINS_NEEDED || s->wins_b >= TTT_SET_WINS_NEEDED ||
           ttt_set_rounds_played(s) >= TTT_SET_MAX_ROUNDS;
}

int ttt_set_leader(const ttt_set *s)
{
    return s->wins_a > s->wins_b ? 1 : (s->wins_a < s->wins_b ? -1 : 0);
}
