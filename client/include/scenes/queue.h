/*
 * queue.h - the "FINDING A FOE..." screen shown while matchmaking.
 *
 * Shows the player's name, their streak, wins, draws and losses, and a LEAVE
 * button (Esc works too) that takes them back to the title.
 */
#ifndef TTT_QUEUE_H
#define TTT_QUEUE_H

#include "net/profile.h"

/* Returns 1 when the player asked to leave the queue. */
int  queue_update(void);

/* time = seconds since the screen opened. */
void queue_draw(const player_profile *p, float time);

/* Writes the queue screen's icons to dir/icons/ (see ui_icon_export). */
int queue_export_icons(const char *dir);

#endif
