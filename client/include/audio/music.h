/*
 * music.h - the background music from assets/music, streamed and looped.
 *
 * Each part of the game has its own: the menu, the queue and the match.
 * One match track plays through a whole match, rematches included; the
 * next match gets another one. The tracks are the table at the top of
 * music.c. A missing file, or a machine with no sound, just plays nothing.
 */
#ifndef TTT_MUSIC_H
#define TTT_MUSIC_H

typedef enum { MUSIC_NONE, MUSIC_MENU, MUSIC_QUEUE, MUSIC_MATCH, MUSIC_KINDS } music_kind;

/* Every frame: what should be playing now. When that changes, the old
 * track fades out and then the new one starts. muffled: it sounds like
 * it's coming from the next room. After sfx_load(), which opens the audio
 * device. */
void music_update(music_kind want, int muffled, float dt);

/* How loud all of it is, over PLAY_LUFS: 0 to 1. */
void music_set_volume(float volume);

void music_unload(void);   /* before sfx_unload() */

#endif
