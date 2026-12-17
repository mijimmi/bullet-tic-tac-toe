/*
 * sfx.h - the sound effects: assets/sounds/sfx_*.ogg, played by name.
 *
 * The files are all equally loud (tools/level_sfx.py); how loud each one
 * plays is the table at the top of sfx.c. A missing file, or a machine
 * with no sound, just plays nothing.
 */
#ifndef TTT_SFX_H
#define TTT_SFX_H

typedef enum {
    SFX_BUTTON,       /* a button is pressed */
    SFX_TYPE,         /* a key, typing your name */
    SFX_MENU_TICK,    /* the title's TICK and TOCK pulsing, very quiet */
    SFX_MENU_TOCK,
    SFX_POPUP,        /* a panel opens; pitched up / down: ready / not ready */
    SFX_DISCONNECT,   /* someone's connection dropped */
    SFX_MATCH_FOUND,  /* a foe turned up */
    SFX_COIN_FLIP,    /* the coin for X and O is tossed */
    SFX_COIN_LAND,    /* ...and lands on your side */
    SFX_TICK,         /* GET READY, and the last seconds to ready up */
    SFX_GO,           /* GO! */
    SFX_HEARTBEAT,    /* one lub-dub: your clock is running low */
    SFX_CLOCK_SMASH,  /* a clock ran out, its bar bursts */
    SFX_WIN,          /* the round, from your side */
    SFX_LOSE,
    SFX_DRAW,
    SFX_SLASH,        /* the samurai's blade */
    SFX_SMASH,        /* the knight's hammer */
    SFX_COUNT
} sfx_id;

void sfx_load(void);     /* opens the audio device too; after InitWindow */
void sfx_unload(void);

/* How loud all of them are, over the mix: 0 to 1. */
void sfx_set_volume(float volume);

void sfx_play(sfx_id id);
/* At a fraction of its usual volume, and pitched (1 = as recorded). */
void sfx_play_at(sfx_id id, float volume, float pitch);

#endif
