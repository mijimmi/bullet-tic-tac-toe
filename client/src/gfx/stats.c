#include "gfx/stats.h"

#include <math.h>
#include <stdio.h>

#include "gfx/fx.h"
#include "gfx/ui.h"

/* How big a block is drawn: icon pixel size, text size, and where the
 * number and label sit under the icons' baseline. */
typedef struct { float px, text, num_y, label_y, base; } stats_look;
static const stats_look FULL = { UI_PX, 14.0f, 8.0f, 30.0f, 32.0f };
static const stats_look COMPACT = { 2.0f, 10.0f, 6.0f, 21.0f, 34.0f };

static fx_sheet flame = { .name = "flame", .w = 12, .h = 12 };

void stats_unload(void) { fx_sheet_unload(&flame); }

/* One column centered on cx. base = bottom of the icons: they share it so
 * different heights line up; the number and label go under it. icon NULL:
 * the flame, drawn by the caller. */
static void stat(const char *icon, int value, int known, const char *label, Color c,
                 float cx, float base, const stats_look *k, float a)
{
    char num[16];

    if (icon)
        ui_icon_draw(icon, (Vector2){ cx - ui_icon_width(icon, k->px) / 2.0f, base - ui_icon_height(icon, k->px) }, k->px, a);
    if (known)
        snprintf(num, sizeof num, "%d", value);
    else
        snprintf(num, sizeof num, "-");
    ui_shadow_text(num, cx, base + k->num_y, k->text, c, a);
    ui_shadow_text(label, cx, base + k->label_y, k->text, (Color){ 200, 190, 230, 255 }, a);
}

/* Embers drifting up off the flame: single pixels that rise, sway and fade. */
static void embers(float cx, float base, float time, float px, float a)
{
    static const Color HOT[] = { { 255, 200, 92, 255 }, { 236, 104, 104, 255 }, { 255, 244, 214, 255 } };
    int i;
    for (i = 0; i < 4; i++) {
        float life = 0.9f + 0.25f * (float)i;
        float t = fmodf(time + (float)i * 0.37f, life) / life;          /* 0..1 over its rise */
        float x = cx + (float)((i * 5) % 7 - 3) * px + sinf(time * 5.0f + (float)i * 2.1f) * px;
        float y = base - 7.0f * px - t * 5.0f * px;   /* stays inside the panel */
        DrawRectangleRec((Rectangle){ floorf(x / px) * px, floorf(y / px) * px, px, px },
                         Fade(HOT[i % 3], a * (1.0f - t)));
    }
}

static void draw_block(const player_profile *p, Rectangle r, float time, const stats_look *k, float a)
{
    float col = r.width / 4.0f, base = r.y + k->base;
    int i;

    /* ~9 frames a second, A B A C, so it flickers and leans side to side. */
    fx_sheet_draw(&flame, (const int[]){ 0, 1, 0, 2 }[(int)(time * 9.0f) % 4],
                  (Vector2){ r.x + col * 0.5f, base - (float)flame.h * k->px / 2.0f }, k->px, a);
    stat(NULL, p->streak, p->known, "STRK", UI_GOLD, r.x + col * 0.5f, base, k, a);
    embers(r.x + col * 0.5f, base, time, k->px, a);
    stat("crown",  p->wins,   p->known, "WINS", UI_LAVENDER, r.x + col * 1.5f, base, k, a);
    stat("shield", p->draws,  p->known, "DRAW", UI_CREAM,    r.x + col * 2.5f, base, k, a);
    stat("skull",  p->losses, p->known, "LOSS", UI_CORAL,    r.x + col * 3.5f, base, k, a);
    /* Thin dividers between the columns. */
    for (i = 1; i < 4; i++)
        DrawRectangle((int)(r.x + col * (float)i), (int)r.y + 14, 2, (int)r.height - 28, Fade(WHITE, 0.10f * a));
}

void stats_draw(const player_profile *p, Rectangle r, float time, float a) { draw_block(p, r, time, &FULL, a); }

void stats_draw_compact(const player_profile *p, Rectangle r, float time, float a)
{
    draw_block(p, r, time, &COMPACT, a);
}
