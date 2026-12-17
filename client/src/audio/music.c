#include "audio/music.h"

#include <math.h>
#include <string.h>

#include "raylib.h"

/* To add a track, put a loop in assets/music and add a line here. Several of
 * a kind take turns at random. lufs is how loud the file is, so they all play
 * equally loud; it's the "I:" that this prints at the end:
 *   ffmpeg -i <file> -af ebur128 -f null -
 * boost makes one louder (or quieter, below 0) than the rest, in dB.       */
static const struct { music_kind kind; const char *file; float lufs, boost; } TRACKS[] = {
    { MUSIC_MENU,  "assets/music/music_menu_new_challenger.ogg", -13.1f, 3.0f },
    { MUSIC_QUEUE, "assets/music/music_queue_play_it_cool.ogg",  -16.3f, 0.0f },
    { MUSIC_MATCH, "assets/music/music_match_dragon_slayer.ogg", -9.8f,  0.0f },
    { MUSIC_MATCH, "assets/music/music_match_shamisen.ogg",      -12.1f, 0.0f },
};
#define TRACK_N ((int)(sizeof TRACKS / sizeof TRACKS[0]))

#define PLAY_LUFS (-27.0f)   /* how loud music plays, well under the sound effects: lower is quieter */
#define FADE_IN   0.6f       /* seconds */
#define FADE_OUT  0.9f
#define MUFFLE_HZ 700.0f     /* muffled, only what's below this gets through */
#define MUFFLE_IN 0.25f      /* seconds to get there and back */

static Music music;
static music_kind playing;   /* what's loaded and going */
static int   track;
static int   last[MUSIC_KINDS];   /* the last track of each kind, + 1 */
static float level;          /* 0..1, the fade */
static float all_volume = 1.0f;

static volatile float muffle;     /* 0 = clear, 1 = muffled */
static float low[2][2];           /* the filter's memory: two passes, left and right */

/* Runs on the audio thread, over each bit of music about to play. */
static void muffle_filter(void *buffer, unsigned int frames)
{
    const float k = 1.0f - expf(-2.0f * PI * MUFFLE_HZ / 48000.0f);
    float *s = buffer, m = muffle;
    unsigned int i;
    int ch;

    for (i = 0; i < frames; i++)
        for (ch = 0; ch < 2; ch++, s++) {
            low[0][ch] += (*s - low[0][ch]) * k;
            low[1][ch] += (low[0][ch] - low[1][ch]) * k;
            *s += (low[1][ch] - *s) * m;
        }
}

/* Any track of this kind but the last one, unless it's the only one; -1 if there's none. */
static int pick(music_kind kind)
{
    int found[TRACK_N], n = 0, i;
    for (i = 0; i < TRACK_N; i++)
        if (TRACKS[i].kind == kind && i + 1 != last[kind])
            found[n++] = i;
    return n ? found[GetRandomValue(0, n - 1)] : last[kind] - 1;
}

static void start(music_kind kind)
{
    playing = kind;                           /* even if it fails: don't try again every frame */
    level = 0.0f;
    memset(&music, 0, sizeof music);
    track = pick(kind);
    if (track < 0)
        return;
    last[kind] = track + 1;
    SetAudioStreamBufferSizeDefault(16384);   /* a third of a second each, so a slow frame doesn't leave a gap */
    music = LoadMusicStream(TRACKS[track].file);
    SetAudioStreamBufferSizeDefault(0);
    if (!IsMusicValid(music))
        return;
    music.looping = true;
    memset(low, 0, sizeof low);
    AttachAudioStreamProcessor(music.stream, muffle_filter);
    SetMusicVolume(music, 0.0f);
    PlayMusicStream(music);
}

void music_set_volume(float volume) { all_volume = volume; }

void music_unload(void)
{
    if (playing != MUSIC_NONE && IsMusicValid(music)) {
        DetachAudioStreamProcessor(music.stream, muffle_filter);
        UnloadMusicStream(music);
    }
    playing = MUSIC_NONE;
}

void music_update(music_kind want, int muffled, float dt)
{
    float m = muffle + (muffled ? dt : -dt) / MUFFLE_IN;

    if (!IsAudioDeviceReady())
        return;
    muffle = fmaxf(0.0f, fminf(m, 1.0f));
    if (playing != MUSIC_NONE && playing != want && level <= 0.0f)
        music_unload();
    if (playing == MUSIC_NONE && want != MUSIC_NONE)
        start(want);
    if (playing == MUSIC_NONE)
        return;
    level += playing == want ? dt / FADE_IN : -dt / FADE_OUT;
    level = fmaxf(0.0f, fminf(level, 1.0f));
    if (!IsMusicValid(music))
        return;
    SetMusicVolume(music, all_volume * level * powf(10.0f, (PLAY_LUFS + TRACKS[track].boost - TRACKS[track].lufs) / 20.0f));
    UpdateMusicStream(music);
}
