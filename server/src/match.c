#include "match.h"

#include "protocol.h"

void match_init(match *m, int a, int b, int x_conn, long long now_ms)
{
    m->active = 1;
    m->a = a;
    m->b = b;
    m->round_no = 0;
    ttt_set_init(&m->set);
    match_next_round(m, x_conn, now_ms);   /* round 1 */
}

void match_next_round(match *m, int x_conn, long long now_ms)
{
    m->x_conn = x_conn;
    m->o_conn = x_conn == m->a ? m->b : m->a;
    m->round_no++;
    m->deadline = now_ms + TTT_READY_MS;
}

void match_start_round(match *m, long long start_ms)
{
    ttt_round_start(&m->round, TTT_CLOCK_MS, start_ms);
}

ttt_mark match_mark_of(const match *m, int conn)
{
    return conn == m->x_conn ? TTT_X : TTT_O;
}

int match_winner_conn(const match *m)
{
    if (m->round.winner == TTT_X)
        return m->x_conn;
    if (m->round.winner == TTT_O)
        return m->o_conn;
    return -1;
}

int match_result_for_a(const match *m)
{
    int winner = match_winner_conn(m);
    if (winner < 0)
        return 0;
    return winner == m->a ? 1 : -1;
}
