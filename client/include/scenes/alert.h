/*
 * alert.h - the "someone disconnected" screen, laid over whatever scene was
 * up when it happened:
 *
 *   ALERT_YOU_DROPPED   the connection to the server dropped (mid-round
 *                       that round counts as a forfeit); BACK TO TITLE
 *   ALERT_NO_SERVER     couldn't find or reach a server; BACK TO TITLE
 *   ALERT_FOE_DROPPED   the foe disconnected mid-round: you win it by
 *                       FORFEIT and the match ends
 *   ALERT_FOE_LEFT      the foe left during the rematch choice (FIND NEW FOE
 *                       or a disconnect: the server says the same 210 QUEUED)
 *   ALERT_FOE_DECLINED  you asked for a rematch and the foe never answered
 *   ALERT_FOE_NO_SHOW   the foe didn't ready up on the match-found screen
 *
 * For the foe cases the server has already put you back in the queue:
 * FIND NEW FOE goes to the queue screen (it does so by itself after a few
 * seconds), MAIN MENU leaves the queue for the title.
 */
#ifndef TTT_ALERT_H
#define TTT_ALERT_H

#include "protocol.h"

typedef enum {
    ALERT_NONE = 0,
    ALERT_YOU_DROPPED,
    ALERT_NO_SERVER,
    ALERT_FOE_DROPPED,
    ALERT_FOE_LEFT,
    ALERT_FOE_DECLINED,
    ALERT_FOE_NO_SHOW
} alert_kind;

typedef enum { ALERT_STAY = 0, ALERT_FIND_FOE, ALERT_TITLE } alert_action;

typedef struct {
    alert_kind kind;
    float time;                      /* seconds since it opened */
    char  foe[TTT_MAX_NICK + 1];
    int   mid_round;                 /* ALERT_YOU_DROPPED: a round was being played */
    int   by_address;                /* ALERT_NO_SERVER: --server gave the address */
    int   has_score, wins, losses, draws;
} alert_scene;

/* Seconds until a foe alert goes on to the queue by itself. */
#define ALERT_AUTO_S 8.0f

void alert_open(alert_scene *a, alert_kind kind, const char *foe_nick);
void alert_set_score(alert_scene *a, int wins, int losses, int draws);
alert_action alert_update(alert_scene *a, float dt);
void alert_draw(const alert_scene *a);

/* Writes the alert's icons (plug, socket) to dir/icons/. */
int alert_export_icons(const char *dir);

#endif
