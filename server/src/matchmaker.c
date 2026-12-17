/*
 * matchmaker.c - who plays whom.
 *
 * The queue is an array kept in join order: queue[0] has waited longest.
 * Pure logic, no sockets and no clock of its own (the caller passes the
 * time in), so tests/test_main.c can run it with made-up times.
 */
#include "matchmaker.h"

#include <string.h>

#include "protocol.h"

typedef struct {
    int       conn;
    int       rating;
    long long joined_ms;
} waiter;

static waiter queue[TTT_MAX_CLIENTS];
static int    count = 0;

static int index_of(int conn)
{
    int i;
    for (i = 0; i < count; i++)
        if (queue[i].conn == conn)
            return i;
    return -1;
}

/* Takes queue[i] out, sliding the rest down so the join order stays. */
static void remove_at(int i)
{
    for (; i < count - 1; i++)
        queue[i] = queue[i + 1];
    count--;
}

void matchmaker_enqueue(int conn, int rating, long long now_ms)
{
    if (index_of(conn) >= 0 || count == TTT_MAX_CLIENTS)
        return;   /* already waiting (keep their place), or no room */
    queue[count].conn = conn;
    queue[count].rating = rating;
    queue[count].joined_ms = now_ms;
    count++;
}

void matchmaker_enqueue_front(int conn, int rating, long long now_ms)
{
    int i = index_of(conn);

    if (i < 0 && count == TTT_MAX_CLIENTS)
        return;   /* full */
    if (i >= 0)
        remove_at(i);   /* already waiting: move them to the front */

    memmove(&queue[1], &queue[0], (size_t)count * sizeof queue[0]);
    queue[0].conn = conn;
    queue[0].rating = rating;
    queue[0].joined_ms = now_ms;
    count++;
}

void matchmaker_remove(int conn)
{
    int i = index_of(conn);
    if (i >= 0)
        remove_at(i);
}

/* How far from its own rating queue[i] accepts, given how long it waited. */
static long long window_of(int i, long long now_ms)
{
    long long waited = now_ms - queue[i].joined_ms;
    if (waited < 0)
        waited = 0;
    return MM_WINDOW_START + waited * MM_WINDOW_GROWTH / 1000;
}

void matchmaker_tick(long long now_ms, mm_pair_fn on_pair, void *user)
{
    int i = 0;

    /* Oldest first: whoever has waited longest picks first. */
    while (i < count) {
        long long window = window_of(i, now_ms);
        int best = -1, best_gap = 0, j, a, b;

        /* The closest rating inside i's window. On a tie the one who
         * joined earlier wins (strict <). */
        for (j = 0; j < count; j++) {
            int gap;
            if (j == i)
                continue;
            gap = queue[i].rating - queue[j].rating;
            if (gap < 0)
                gap = -gap;
            if (gap <= window && (best < 0 || gap < best_gap)) {
                best = j;
                best_gap = gap;
            }
        }

        if (best < 0) {
            i++;   /* nobody close enough yet; maybe on a later tick */
            continue;
        }

        /* Take both out of the queue, then tell the server. Removing the
         * higher index first keeps the lower one where it is. */
        a = queue[i].conn;
        b = queue[best].conn;
        remove_at(best > i ? best : i);
        remove_at(best > i ? i : best);
        on_pair(a, b, user);

        i = 0;   /* the queue changed: start again from the oldest */
    }
}
