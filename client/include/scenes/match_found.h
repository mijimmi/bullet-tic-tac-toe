/*
 * match_found.h - the MATCH FOUND! screen between the queue and the game.
 *
 * It also opens before every rematch, headed "ROUND N" instead: each
 * round gets its own coin flip and ready check (220 MATCH ... <round>).
 *
 * Shows you and your foe side by side (name, rating, streak, wins, draws,
 * losses), then flips a coin for X and O. The server already picked the
 * sides (220 MATCH); the flip only reveals them, with a random number of
 * spins so the first face gives nothing away. When it lands, your side's
 * color pushes the other off the backdrop (backdrop_set_takeover) and the
 * READY button unlocks. AUTO-READY sends READY the moment it lands.
 *
 * Timeline, seconds since the screen opened:
 *   0.00  banner slams in, cards slide in from the sides
 *   0.45  the coin is tossed and spins, slowing down
 *  ~1.9   it lands: lightning, the side is shown, READY unlocks
 *  ~2.3   your side surges across the backdrop (done ~0.9 s later)
 */
#ifndef TTT_MATCH_FOUND_H
#define TTT_MATCH_FOUND_H

#include "net/profile.h"
#include "protocol.h"

#define MF_MAX_FLIPS 16

typedef struct {
    char  side;                        /* 'X' or 'O': yours */
    int   round;                       /* 1 = a new match, 2.. = a rematch */
    char  foe_nick[TTT_MAX_NICK + 1];
    int   foe_rating;
    float time;                        /* seconds since the screen opened */
    int   you_ready, foe_ready;
    int   flips;                       /* how many times the coin turns over */
    float flip_end[MF_MAX_FLIPS];      /* when each turn ends (seconds) */
} match_found;

/* Opens the screen from a 220 MATCH line's text ("MATCH X bob 1185 5000",
 * or with a round number on the end: "MATCH O bob 1185 5000 2").
 * Returns 0 if the line doesn't parse. */
int  match_found_start(match_found *m, const char *text);

/* Returns 1 the frame you become ready (by click or auto-ready): send
 * READY then. auto_ready is the tick box, which this flips when clicked. */
int  match_found_update(match_found *m, float dt, int *auto_ready);

/* 222 OPP_READY arrived. */
void match_found_foe_ready(match_found *m);

/* Where the backdrop's takeover should be now (-1..1); keep calling it
 * after the screen closes so the push can finish. */
float match_found_takeover(const match_found *m);

/* Moves the screen's clock on without input (for after it closes). */
void match_found_animate(match_found *m, float dt);

void match_found_unload(void);
void match_found_draw(const match_found *m, const player_profile *you, const player_profile *foe, int auto_ready);

#endif
