#include "audio/sfx.h"

#include <string.h>

#include "raylib.h"

/* The mix. 1 is the loudest: the big hits. Things you hear all the time
 * (buttons, ticks) sit well under them. */
static const struct { const char *file; float volume; } SFX[SFX_COUNT] = {
    [SFX_BUTTON]      = { "assets/sounds/sfx_button.ogg",       0.40f },
    [SFX_TYPE]        = { "assets/sounds/sfx_type.ogg",         0.60f },
    [SFX_MENU_TICK]   = { "assets/sounds/sfx_menu_tick.ogg",    0.07f },
    [SFX_MENU_TOCK]   = { "assets/sounds/sfx_menu_tock.ogg",    0.07f },
    [SFX_POPUP]       = { "assets/sounds/sfx_popup.ogg",        0.40f },
    [SFX_DISCONNECT]  = { "assets/sounds/sfx_disconnect.ogg",   0.60f },
    [SFX_MATCH_FOUND] = { "assets/sounds/sfx_match_found.ogg",  0.70f },
    [SFX_COIN_FLIP]   = { "assets/sounds/sfx_coin_flip.ogg",    0.45f },
    [SFX_COIN_LAND]   = { "assets/sounds/sfx_coin_land.ogg",    0.65f },
    [SFX_TICK]        = { "assets/sounds/sfx_clock_tick.ogg",   0.35f },
    [SFX_GO]          = { "assets/sounds/sfx_go.ogg",           0.60f },
    [SFX_HEARTBEAT]   = { "assets/sounds/sfx_heartbeat.ogg",    0.60f },
    [SFX_CLOCK_SMASH] = { "assets/sounds/sfx_clock_smash.ogg",  0.90f },
    [SFX_WIN]         = { "assets/sounds/sfx_win.ogg",          0.70f },
    [SFX_LOSE]        = { "assets/sounds/sfx_lose.ogg",         0.70f },
    [SFX_DRAW]        = { "assets/sounds/sfx_draw.ogg",         0.70f },
    [SFX_SLASH]       = { "assets/sounds/sfx_slash.ogg",        0.80f },
    [SFX_SMASH]       = { "assets/sounds/sfx_smash.ogg",        1.00f },
};

/* A sound can overlap itself this many times (the X's two slashes). */
#define VOICES 3

static Sound sounds[SFX_COUNT][VOICES];   /* [0] holds the samples, the rest share them */
static int   next_voice[SFX_COUNT];
static float all_volume = 1.0f;

void sfx_load(void)
{
    int i, v;
    InitAudioDevice();
    if (!IsAudioDeviceReady())
        return;
    for (i = 0; i < SFX_COUNT; i++) {
        sounds[i][0] = LoadSound(SFX[i].file);
        if (!IsSoundValid(sounds[i][0]))
            continue;
        for (v = 1; v < VOICES; v++)
            sounds[i][v] = LoadSoundAlias(sounds[i][0]);
    }
}

void sfx_unload(void)
{
    int i, v;
    if (!IsAudioDeviceReady())
        return;
    for (i = 0; i < SFX_COUNT; i++) {
        if (!IsSoundValid(sounds[i][0]))
            continue;
        for (v = 1; v < VOICES; v++)
            UnloadSoundAlias(sounds[i][v]);
        UnloadSound(sounds[i][0]);
    }
    memset(sounds, 0, sizeof sounds);
    CloseAudioDevice();
}

void sfx_set_volume(float volume) { all_volume = volume; }

void sfx_play(sfx_id id) { sfx_play_at(id, 1.0f, 1.0f); }

void sfx_play_at(sfx_id id, float volume, float pitch)
{
    Sound s = sounds[id][next_voice[id]];
    if (!IsSoundValid(s))
        return;
    next_voice[id] = (next_voice[id] + 1) % VOICES;
    SetSoundVolume(s, SFX[id].volume * volume * all_volume);
    SetSoundPitch(s, pitch);
    PlaySound(s);
}
