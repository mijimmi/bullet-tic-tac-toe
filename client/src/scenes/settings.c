#include "scenes/settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "raylib.h"

#include "audio/music.h"
#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/ui.h"

#define FILE_NAME "settings.txt"
#define STEP      5        /* percent */

enum { MASTER, MUSIC, SFX, SLIDERS };

static const struct { const char *label, *key; Color color; } SLIDER[SLIDERS] = {
    { "MASTER", "master", { 255, 200, 92, 255 } },
    { "MUSIC",  "music",  { 150, 140, 255, 255 } },
    { "SFX",    "sfx",    { 236, 104, 104, 255 } },
};

static int level[SLIDERS] = { 100, 100, 100 };   /* percent */

/* ---- Layout (canvas px) ---- */
#define CARD_W  432.0f
#define CARD_H  336.0f
#define CARD_Y  192.0f
#define BAND_H  63.0f
#define ROW_Y   102.0f     /* the first slider's middle, from the card's top */
#define ROW_GAP 54.0f
#define TRACK_X 117.0f     /* from the card's left */
#define TRACK_W 222.0f
#define TRACK_H 12.0f
#define KNOB_W  15.0f
#define KNOB_H  30.0f
#define TEXT    15.0f

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

static Rectangle card(void) { return ui_snap_rect((Rectangle){ (SCREEN_W - CARD_W) / 2.0f, CARD_Y, CARD_W, CARD_H }); }

static Rectangle back_button(void)
{
    Rectangle r = card();
    return ui_snap_rect((Rectangle){ r.x + (r.width - 144.0f) / 2.0f, r.y + r.height - 63.0f, 144.0f, 39.0f });
}

static Rectangle track(int i)
{
    Rectangle r = card();
    return ui_snap_rect((Rectangle){ r.x + TRACK_X, r.y + ROW_Y + (float)i * ROW_GAP - TRACK_H / 2.0f, TRACK_W, TRACK_H });
}

/* Where a slider can be grabbed: the whole row between its label and number. */
static Rectangle grab_area(int i)
{
    Rectangle t = track(i);
    return (Rectangle){ t.x - KNOB_W, t.y - 15.0f, t.width + 2.0f * KNOB_W, t.height + 30.0f };
}

/* ---- The levels ---- */

/* Squared, so half way along sounds about half as loud. */
static float gain(int i)
{
    float v = (float)level[i] / 100.0f;
    return v * v;
}

static void apply(void)
{
    SetMasterVolume(gain(MASTER));
    music_set_volume(gain(MUSIC));
    sfx_set_volume(gain(SFX));
}

void settings_load(void)
{
    FILE *f = fopen(FILE_NAME, "r");
    char key[16];
    int i, v;

    while (f && fscanf(f, "%15s %d", key, &v) == 2)
        for (i = 0; i < SLIDERS; i++)
            if (strcmp(key, SLIDER[i].key) == 0 && v >= 0 && v <= 100)
                level[i] = v;
    if (f)
        fclose(f);
    apply();
}

static void save(void)
{
    FILE *f = fopen(FILE_NAME, "w");
    int i;
    if (!f)
        return;   /* a folder we can't write to: the levels last until the game closes */
    for (i = 0; i < SLIDERS; i++)
        fprintf(f, "%s %d\n", SLIDER[i].key, level[i]);
    fclose(f);
}

static void set_level(int i, int v)
{
    v = v < 0 ? 0 : (v > 100 ? 100 : v);
    if (v == level[i])
        return;
    level[i] = v;
    apply();
    if (i != MUSIC)   /* the music is already playing; let the others be heard */
        sfx_play(SFX_TYPE);
}

/* ---- Input ---- */

void settings_open(settings_panel *s)
{
    memset(s, 0, sizeof *s);
    s->open = 1;
    sfx_play(SFX_POPUP);
}

void settings_update(settings_panel *s, float dt)
{
    Vector2 m = GetMousePosition();
    int i, key, turn = 0, over = -1;

    s->time += dt;
    while (GetCharPressed() != 0) {}   /* nothing typed here reaches the name box */

    for (i = 0; i < SLIDERS; i++)
        if (CheckCollisionPointRec(m, grab_area(i)))
            over = i;
    if (over >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        s->selected = over;
        s->dragging = 1;
    }
    if (s->dragging) {
        Rectangle t = track(s->selected);
        set_level(s->selected, (int)roundf(clamp01((m.x - t.x) / t.width) * 100.0f / STEP) * STEP);
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            s->dragging = 0;
            save();
        }
        SetMouseCursor(MOUSE_CURSOR_RESIZE_EW);
        return;   /* letting go over BACK, or beside the card, is not a click there */
    }

    while ((key = GetKeyPressed()) != 0) {
        if (key == KEY_ESCAPE || key == KEY_ENTER || key == KEY_KP_ENTER)
            s->open = 0;
        else if (key == KEY_UP || key == KEY_DOWN)
            s->selected = (s->selected + (key == KEY_DOWN ? 1 : SLIDERS - 1)) % SLIDERS;
        else if (key == KEY_LEFT || key == KEY_RIGHT)
            turn += key == KEY_RIGHT ? 1 : -1;
    }
    turn += IsKeyPressedRepeat(KEY_RIGHT) - IsKeyPressedRepeat(KEY_LEFT);
    if (turn) {
        set_level(s->selected, level[s->selected] + turn * STEP);
        save();
    }

    if (ui_pressed(back_button()) || (ui_clicked(backdrop_view()) && !CheckCollisionPointRec(m, card())))
        s->open = 0;
    SetMouseCursor(!s->open ? MOUSE_CURSOR_DEFAULT
                   : over >= 0 || CheckCollisionPointRec(m, back_button()) ? MOUSE_CURSOR_POINTING_HAND
                                                                          : MOUSE_CURSOR_DEFAULT);
}

/* ---- Drawing ---- */

static void draw_text(const char *text, float x, float mid_y, Color c, float a)
{
    float y = mid_y - TEXT / 2.0f;
    ui_draw_text(ui_font(), text, (Vector2){ x - UI_PX, y + UI_PX }, TEXT, TEXT / 10.0f, Fade(UI_INK, a));
    ui_draw_text(ui_font(), text, (Vector2){ x, y }, TEXT, TEXT / 10.0f, Fade(c, a));
}

static void draw_slider(const settings_panel *s, int i, float a)
{
    Rectangle r = card(), t = track(i), knob;
    float mid = t.y + t.height / 2.0f, at = ui_snap(t.width * (float)level[i] / 100.0f);
    int on = i == s->selected;
    Color c = SLIDER[i].color;
    const char *value = level[i] ? TextFormat("%d%%", level[i]) : "OFF";

    draw_text(SLIDER[i].label, r.x + 30.0f, mid, on ? WHITE : UI_CREAM, a);
    draw_text(value, r.x + r.width - 30.0f - ui_measure_text(ui_font(), value, TEXT, TEXT / 10.0f).x, mid,
              level[i] ? c : UI_CREAM, a);

    ui_well(t, BLANK, a);
    DrawRectangleRec((Rectangle){ t.x, t.y + UI_PX, at, t.height - 2.0f * UI_PX }, Fade(c, a));
    DrawRectangleRec((Rectangle){ t.x, t.y + t.height - 2.0f * UI_PX, at, UI_PX }, Fade(UI_INK, 0.35f * a));

    knob = ui_snap_rect((Rectangle){ t.x + at - KNOB_W / 2.0f, mid - KNOB_H / 2.0f, KNOB_W, KNOB_H });
    DrawRectangleRec((Rectangle){ knob.x - UI_PX, knob.y + UI_PX, knob.width, knob.height }, Fade(UI_INK, a));
    DrawRectangleRec(knob, Fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ knob.x + UI_PX, knob.y + UI_PX, knob.width - 2.0f * UI_PX, knob.height - 2.0f * UI_PX },
                     Fade(on ? WHITE : UI_CREAM, a));
    DrawRectangleRec((Rectangle){ knob.x + UI_PX, knob.y + knob.height - 3.0f * UI_PX, knob.width - 2.0f * UI_PX, 2.0f * UI_PX },
                     Fade(c, a));
}

void settings_draw(const settings_panel *s)
{
    Rectangle r = card();
    float a = clamp01(s->time / 0.15f);
    int i;

    if (!s->open)
        return;
    DrawRectangleRec(backdrop_view(), Fade((Color){ 8, 4, 18, 255 }, 0.7f * a));
    ui_card(r, UI_LAVENDER, BAND_H, s->time, a);
    ui_shadow_text("SETTINGS", SCREEN_W / 2.0f, r.y + 17.0f, 30.0f, WHITE, a);
    for (i = 0; i < SLIDERS; i++)
        draw_slider(s, i, a);
    ui_button(back_button(), "BACK", ui_font(), 15.0f, NULL, UI_PLUM, UI_CORAL, a);
}
