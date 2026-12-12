#include "scenes/queue.h"

#include <math.h>

#include "raylib.h"

#include "gfx/backdrop.h"
#include "gfx/stats.h"
#include "gfx/ui.h"


#define TITLE_Y   196.0f
#define NICK_Y    270.0f
#define FADE_IN   0.30f

static const Rectangle STATS = { 168, 322, 304, 84 };
static const Rectangle LEAVE = { 216, 448, 208, 58 };

/* ---- Pixel icons -------------------------------------------------------------
 * One character per pixel; see ui_icon. '#' is always the ink outline. */

/* A doorway with an arrow walking out of it. */
static const char *const EXIT_ROWS[] = {
    "#######.....",
    "#ddddd#.....",
    "#ddddd#.a...",
    "#ddddd#.aa..",
    "#dddaaaaaaa.",
    "#dkdaaaaaaaa",
    "#dddaaaaaaa.",
    "#ddddd#.aa..",
    "#ddddd#.a...",
    "#ddddd#.....",
    "#######.....",
};
static const Color EXIT_COLORS[] = { { 30, 22, 38, 255 }, { 122, 38, 92, 255 }, { 255, 200, 92, 255 }, { 255, 240, 226, 255 } };
static const ui_icon EXIT = { EXIT_ROWS, 11, "#dka", EXIT_COLORS, "exit" };

int queue_export_icons(const char *dir) { return ui_icon_export(&EXIT, dir); }

/* ---- Drawing ---------------------------------------------------------------- */

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

int queue_update(void)
{
    if (IsKeyPressed(KEY_ESCAPE))
        return 1;
    return ui_clicked(LEAVE);
}

void queue_draw(const player_profile *p, float time)
{
    const char *dots = "..." + (3 - (int)(time * 2.0f) % 4); /* "", ".", "..", "..." */
    Font font = ui_font();
    /* Measured with all three dots so the words don't shift as dots come and go. */
    float w = ui_measure_text(font, "FINDING A FOE...", 40.0f, 4.0f).x;
    float a = clamp01(time / FADE_IN);
    float x = floorf((SCREEN_W - w) / 2.0f);

    backdrop_draw(time);

    ui_draw_text(font, TextFormat("FINDING A FOE%s", dots), (Vector2){ x - 3.0f, TITLE_Y + 3.0f }, 40.0f, 4.0f, UI_INK);
    ui_draw_text(font, TextFormat("FINDING A FOE%s", dots), (Vector2){ x, TITLE_Y }, 40.0f, 4.0f, UI_CREAM);
    {
        char buf[32];
        const char *shown;
        float size = ui_fit_text(p->nick, 300.0f, 30.0f, buf, (int)sizeof buf, &shown);
        ui_shadow_text(shown, SCREEN_W / 2.0f, NICK_Y + (30.0f - size) / 2.0f, size, WHITE, 1.0f);
    }

    ui_panel(STATS, a);
    stats_draw(p, STATS, time, a);

    ui_button(LEAVE, "LEAVE", font, 30.0f, &EXIT, (Color){ 118, 92, 182, 255 }, (Color){ 64, 42, 108, 255 }, a);
}
