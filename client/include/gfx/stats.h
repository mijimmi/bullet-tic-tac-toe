/*
 * stats.h - a player's streak, wins, draws and losses as a row of pixel
 * icons with numbers under them. Used by the queue and match-found screens.
 */
#ifndef TTT_STATS_H
#define TTT_STATS_H

#include "raylib.h"

#include "net/profile.h"

/* Draws the four columns inside r (no panel behind them; use ui_panel).
 * r is laid out for a height of about 84. time drives the flame. */
void stats_draw(const player_profile *p, Rectangle r, float time, float alpha);
/* The same block a size down (2 px icons, smaller text), for the match-found cards. */
void stats_draw_compact(const player_profile *p, Rectangle r, float time, float alpha);

/* Writes the stat icons to dir/icons/ (see ui_icon_export). 1 on success. */
int stats_export_icons(const char *dir);

#endif
