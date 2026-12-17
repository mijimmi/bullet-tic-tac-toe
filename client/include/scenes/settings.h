/*
 * settings.h - the volume panel over the title screen, opened by its
 * SETTINGS button: MASTER, MUSIC and SFX. 100% is the mix as we made it.
 * The levels are kept in settings.txt next to the game.
 */
#ifndef TTT_SETTINGS_H
#define TTT_SETTINGS_H

typedef struct {
    int   open;
    float time;      /* seconds since it opened */
    int   selected;  /* the slider the arrow keys move */
    int   dragging;  /* the mouse has hold of that slider */
} settings_panel;

/* Reads the saved levels and sets them. After sfx_load(), which opens the audio device. */
void settings_load(void);

void settings_open(settings_panel *s);

/* Call only while it's open; it takes all the input. Drag a slider, or use
 * the arrow keys. BACK, Esc, Enter or a click beside the card closes it. */
void settings_update(settings_panel *s, float dt);
void settings_draw(const settings_panel *s);   /* draws nothing while closed */

#endif
