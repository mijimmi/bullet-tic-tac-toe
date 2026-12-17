/*
 * matchmaker.h - queue of WAITING players, paired by rating.
 *
 * Two players are paired when their rating gap is within a window that
 * starts at MM_WINDOW_START and grows by MM_WINDOW_GROWTH per second of
 * waiting, so close ratings meet first but nobody waits forever.
 */
#ifndef TTT_MATCHMAKER_H
#define TTT_MATCHMAKER_H

#define MM_WINDOW_START   100   /* rating points            */
#define MM_WINDOW_GROWTH   50   /* rating points per second */

/* After a match ends with both players back in the queue (FIND NEW FOE, or
 * the rematch window running out), those two aren't paired with each other
 * again for this long, so anyone else waiting is matched first. Two players
 * alone on the server still meet again once it's over. */
#define MM_AVOID_MS     10000

typedef void (*mm_pair_fn)(int conn_a, int conn_b, void *user);

void matchmaker_enqueue(int conn, int rating, long long now_ms);

/* Puts a player at the front of the queue, ahead of everyone waiting (a
 * failed ready check sends a player who had READY back there). Someone
 * already queued is moved to the front, not added twice. */
void matchmaker_enqueue_front(int conn, int rating, long long now_ms);

void matchmaker_remove(int conn);

/* a and b just played: don't pair them with each other before until_ms
 * (pass now + MM_AVOID_MS). Each keeps one such entry, the newest. Works
 * whether or not they're queued yet. */
void matchmaker_avoid(int a, int b, long long until_ms);

/* conn's connection closed: drop any avoid entry it's part of, so a new
 * player who gets the same conn id isn't held back. */
void matchmaker_forget(int conn);

/* Pairs whoever can be paired right now, calling on_pair for each pair. */
void matchmaker_tick(long long now_ms, mm_pair_fn on_pair, void *user);

#endif
