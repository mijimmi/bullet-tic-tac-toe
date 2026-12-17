#include "scenes/queue.h"

#include <math.h>

#include "raylib.h"

#include "gfx/backdrop.h"
#include "gfx/fx.h"
#include "gfx/stats.h"
#include "gfx/ui.h"

#define TITLE_Y   196.0f
#define NICK_Y    270.0f
#define FADE_IN   0.30f

static const Rectangle STATS = { 168, 322, 304, 84 };
static const Rectangle MENU  = { 216, 448, 208, 58 };

int queue_update(void)
{
    if (IsKeyPressed(KEY_ESCAPE))
        return 1;
    return ui_pressed(MENU);
}

void queue_draw(const player_profile *p, float time)
{
    Font font = ui_font();
    /* Measured with all three dots so the words don't shift as dots come and go. */
    float w = ui_measure_text(font, "FINDING A FOE...", 40.0f, 4.0f).x;
    float a = fx_clamp01(time / FADE_IN);
    float x = floorf((SCREEN_W - w) / 2.0f);

    backdrop_draw(time);

    ui_draw_text(font, TextFormat("FINDING A FOE%s", ui_dots(time)), (Vector2){ x - 3.0f, TITLE_Y + 3.0f }, 40.0f, 4.0f, UI_INK);
    ui_draw_text(font, TextFormat("FINDING A FOE%s", ui_dots(time)), (Vector2){ x, TITLE_Y }, 40.0f, 4.0f, UI_CREAM);
    {
        char buf[32];
        const char *shown;
        float size = ui_fit_text(p->nick, 300.0f, 30.0f, buf, (int)sizeof buf, &shown);
        ui_shadow_text(shown, SCREEN_W / 2.0f, NICK_Y + (30.0f - size) / 2.0f, size, WHITE, 1.0f);
    }

    ui_panel(STATS, a);
    stats_draw(p, STATS, time, a);

    ui_button(MENU, "MENU", font, 30.0f, "exit", (Color){ 118, 92, 182, 255 }, (Color){ 64, 42, 108, 255 }, a);
}
