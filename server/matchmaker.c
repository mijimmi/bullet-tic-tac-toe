#include "matchmaker.h"

void matchmaker_enqueue(int conn, int rating, long long now_ms)
{
    /* TODO(matchmaking): store conn, rating and join time. */
    (void)conn; (void)rating; (void)now_ms;
}

void matchmaker_remove(int conn)
{
    (void)conn;
}

void matchmaker_tick(long long now_ms, mm_pair_fn on_pair, void *user)
{
    /* TODO(matchmaking): oldest waiter first; pair with the closest
     * rating inside its current window. Randomize who gets X. */
    (void)now_ms; (void)on_pair; (void)user;
}
