/*
 * credits.h - who made the game: a credits roll over the title screen,
 * opened by its CREDITS button. The names are listed at the top of
 * credits.c.
 */
#ifndef TTT_CREDITS_H
#define TTT_CREDITS_H

typedef struct {
    int   open;
    float time;     /* seconds since it opened */
    float scroll;   /* how far the list has rolled, canvas px */
    float target;   /* where scroll is easing to */
    int   manual;   /* the player scrolled: it stops rolling by itself */
} credits_roll;

void credits_open(credits_roll *c);

/* Call only while it's open; it takes all the input. The wheel and the
 * up / down keys scroll. BACK, Esc, Enter or a click beside the column
 * closes it. */
void credits_update(credits_roll *c, float dt);
void credits_draw(const credits_roll *c);   /* draws nothing while closed */

#endif
