/*
 * title.h - the title screen (scene LOGIN): logo, the two foes, a
 * nickname box, a Play button, and SETTINGS and CREDITS buttons.
 */
#ifndef TTT_TITLE_H
#define TTT_TITLE_H

#include "raylib.h"

#include "gfx/rig.h"
#include "scenes/credits.h"
#include "scenes/settings.h"

#include "protocol.h"

typedef struct {
    Texture2D knight, samurai;
    Texture2D tick, tock, foes;   /* logo words, stacked */
    Texture2D tock_smashed;       /* TOCK with the circle smash, shown once it lands */
    rig       knight_rig, samurai_rig;   /* plume, hammer, sleeves... lag and settle */
    Font      header_font;        /* No Continue: headers and big buttons */

    char  nick[TTT_MAX_NICK + 1]; /* only [A-Za-z0-9_-] gets typed in */
    int   nick_len;

    float time;         /* seconds since the screen opened (intro + clock) */
    float shake;        /* > 0 while the name box shakes */
    float message_time; /* > 0 while the message below the box shows */
    const char *message;

    credits_roll   credits;    /* these two go over the title while open */
    settings_panel settings;
} title_scene;

void title_load(title_scene *t);
void title_unload(title_scene *t);

/* Handles typing and clicks. Returns 1 on the frame the player presses
 * Play (or Enter) with a valid nickname; the name is in t->nick. */
int  title_update(title_scene *t, float dt);
void title_draw(const title_scene *t);

/* Moves time and the characters' animation on without handling input
 * (title_update does this itself; use it while something plays over the
 * title). */
void title_animate(title_scene *t, float dt);

#endif
