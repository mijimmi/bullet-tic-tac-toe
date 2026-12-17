#include "scenes/alert.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "raylib.h"

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/ui.h"

#define CARD_X 105.0f
#define CARD_Y 150.0f
#define CARD_W 430.0f
#define CARD_H 330.0f

static const Color PLUM_BTN_TOP = { 118, 92, 182, 255 }, PLUM_BTN_BOT = { 64, 42, 108, 255 };
static const Color GREEN_TOP = { 92, 200, 124, 255 }, GREEN_BOT = { 36, 120, 70, 255 };
static const Color DIM = { 200, 190, 230, 255 };

/* ---- Icons: a plug and a socket, drawn apart with a spark between ---- */

static const char *const PLUG_ROWS[7] = {
    "..######..",
    "..#pppp#..",
    "..#pppp#gg",
    "cc#pppp#..",
    "..#pppp#gg",
    "..#pppp#..",
    "..######..",
};
static const char *const SOCKET_ROWS[7] = {
    "######",
    "#ssss#",
    "##sss#",
    "#ssss#",
    "##sss#",
    "#ssss#",
    "######",
};
static const Color PLUG_COLORS[] = { { 30, 22, 38, 255 }, { 255, 240, 226, 255 }, { 200, 190, 230, 255 }, { 150, 140, 190, 255 } };
static const Color SOCKET_COLORS[] = { { 30, 22, 38, 255 }, { 110, 98, 150, 255 } };
static const ui_icon PLUG = { PLUG_ROWS, 7, "#pgc", PLUG_COLORS, "plug" };
static const ui_icon SOCKET = { SOCKET_ROWS, 7, "#s", SOCKET_COLORS, "socket" };

int alert_export_icons(const char *dir)
{
    return ui_icon_export(&PLUG, dir) && ui_icon_export(&SOCKET, dir);
}

static Color fade(Color c, float a)
{
    a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    c.a = (unsigned char)((float)c.a * a);
    return c;
}

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static float ease_out_cubic(float t)
{
    t = 1.0f - clamp01(t);
    return 1.0f - t * t * t;
}

/* ---- State ------------------------------------------------------------------ */

void alert_open(alert_scene *a, alert_kind kind, const char *foe_nick)
{
    memset(a, 0, sizeof *a);
    a->kind = kind;
    if (foe_nick)
        snprintf(a->foe, sizeof a->foe, "%s", foe_nick);
    sfx_play(kind == ALERT_YOU_DROPPED || kind == ALERT_FOE_DROPPED ? SFX_DISCONNECT : SFX_POPUP);
}

void alert_set_score(alert_scene *a, int wins, int losses, int draws)
{
    a->has_score = 1;
    a->wins = wins;
    a->losses = losses;
    a->draws = draws;
}

static int foe_kind(const alert_scene *a)
{
    return a->kind != ALERT_YOU_DROPPED && a->kind != ALERT_NO_SERVER;
}

static Rectangle card(void) { return (Rectangle){ CARD_X, CARD_Y, CARD_W, CARD_H }; }
static Rectangle main_button(const alert_scene *a)
{
    if (!foe_kind(a))
        return (Rectangle){ CARD_X + (CARD_W - 240.0f) / 2.0f, CARD_Y + 228.0f, 240.0f, 54.0f };
    return (Rectangle){ CARD_X + 24.0f, CARD_Y + 228.0f, 186.0f, 54.0f };
}
static Rectangle menu_button(void) { return (Rectangle){ CARD_X + CARD_W - 24.0f - 186.0f, CARD_Y + 228.0f, 186.0f, 54.0f }; }

alert_action alert_update(alert_scene *a, float dt)
{
    Vector2 mouse = GetMousePosition();
    int hand = 0;

    if (a->kind == ALERT_NONE)
        return ALERT_STAY;
    a->time += dt;
    if (a->time < 0.3f)   /* let it land before it takes clicks */
        return ALERT_STAY;
    hand |= CheckCollisionPointRec(mouse, main_button(a));
    if (foe_kind(a))
        hand |= CheckCollisionPointRec(mouse, menu_button());
    SetMouseCursor(hand ? MOUSE_CURSOR_POINTING_HAND : MOUSE_CURSOR_DEFAULT);

    if (ui_pressed(main_button(a)))
        return foe_kind(a) ? ALERT_FIND_FOE : ALERT_TITLE;
    if (foe_kind(a) && ui_pressed(menu_button()))
        return ALERT_TITLE;
    if (foe_kind(a) && (IsKeyPressed(KEY_ENTER) || a->time >= ALERT_AUTO_S))
        return ALERT_FIND_FOE;
    if (!foe_kind(a) && IsKeyPressed(KEY_ENTER))
        return ALERT_TITLE;
    return ALERT_STAY;
}

/* ---- Drawing ------------------------------------------------------------------ */

/* "<name><suffix>" at the biggest size that fits, the name shortened if need be. */
static void headline(const char *name, const char *suffix, float cx, float y, float max_w, float a)
{
    char buf[64], cut[TTT_MAX_NICK + 2];
    float size = 30.0f;
    int n;

    snprintf(buf, sizeof buf, "%s%s", name, suffix);
    if (ui_measure_text(ui_font(), buf, size, size / 10.0f).x > max_w) {
        size = 15.0f;
        for (n = (int)strlen(name); n > 1 && ui_measure_text(ui_font(), buf, size, 1.5f).x > max_w; n--) {
            snprintf(cut, sizeof cut, "%.*s.", n - 1, name);
            snprintf(buf, sizeof buf, "%s%s", cut, suffix);
        }
    }
    ui_shadow_text(buf, cx, y + (30.0f - size) / 2.0f, size, WHITE, a);
}

/* The plug pulled out of its socket, trying to get back in, sparking. */
static void draw_unplugged(float cx, float y, float time, float a)
{
    const float px = 3.0f * UI_PX;
    float tug = ui_snap(fmaxf(0.0f, sinf(time * 2.6f)) * 2.0f * UI_PX);   /* edges toward the socket */
    float plug_w = ui_icon_width(&PLUG, px), sock_w = ui_icon_width(&SOCKET, px);
    float gap = 4.0f * px, total = plug_w + gap + sock_w;
    float x0 = ui_snap(cx - total / 2.0f);
    float sx = x0 + plug_w + gap;

    ui_icon_draw_flat(&PLUG, (Vector2){ x0 - 2.0f * UI_PX + tug, y + 2.0f * UI_PX }, px, UI_INK, a);
    ui_icon_draw_flat(&SOCKET, (Vector2){ sx - 2.0f * UI_PX, y + 2.0f * UI_PX }, px, UI_INK, a);
    ui_icon_draw(&PLUG, (Vector2){ x0 + tug, y }, px, a);
    ui_icon_draw(&SOCKET, (Vector2){ sx, y }, px, a);
    /* A zigzag spark that flickers when the plug gets close. */
    if (tug > UI_PX && (int)(time * 20.0f) % 3 != 0) {
        float bx = x0 + plug_w + tug + UI_PX, my = y + 3.0f * px;
        Color s = (int)(time * 30.0f) % 2 ? UI_GOLD : WHITE;
        DrawRectangleRec((Rectangle){ bx + px, my - px, px, px }, fade(s, a));
        DrawRectangleRec((Rectangle){ bx, my, px, px }, fade(s, a));
        DrawRectangleRec((Rectangle){ bx + px, my + px, px, px }, fade(s, a));
    }
}

/* A door with an arrow walking out of it, for a foe who left. */
static void draw_walkout(float cx, float y, float time, float a)
{
    const float px = 3.0f * UI_PX;
    float x = ui_snap(cx - 6.5f * px);
    float step = ui_snap(fmodf(time * 1.2f, 1.0f) * 3.0f * px);
    Color arrow = fade(UI_CREAM, a * (1.0f - step / (4.0f * px)));
    float ax = x + 5.0f * px + step, ay = y + 3.0f * px;

    DrawRectangleRec((Rectangle){ x - 2.0f * UI_PX, y + 2.0f * UI_PX, 5.0f * px, 7.0f * px }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ x, y, 5.0f * px, 7.0f * px }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ x + px, y + px, 3.0f * px, 5.0f * px }, fade(UI_PLUM, a));
    DrawRectangleRec((Rectangle){ x + px, y + px, 3.0f * px, UI_PX }, fade(WHITE, 0.15f * a));
    DrawRectangleRec((Rectangle){ x + 3.0f * px, y + 3.0f * px, px, px }, fade(UI_GOLD, a));
    /* The arrow: shaft, then the head; shadow first. */
    DrawRectangleRec((Rectangle){ ax - 2.0f * UI_PX, ay + 2.0f * UI_PX, 4.0f * px, px }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ ax + 4.0f * px - 2.0f * UI_PX, ay - px + 2.0f * UI_PX, px, 3.0f * px }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ ax, ay, 4.0f * px, px }, arrow);
    DrawRectangleRec((Rectangle){ ax + 3.0f * px, ay - px, px, 3.0f * px }, arrow);
    DrawRectangleRec((Rectangle){ ax + 4.0f * px, ay, px, px }, arrow);
}

void alert_draw(const alert_scene *a)
{
    float in = clamp01(a->time / 0.2f);
    float slide = 24.0f * (1.0f - ease_out_cubic(a->time / 0.3f));
    Rectangle r = card();
    float cx = r.x + r.width / 2.0f;
    const char *tab, *suffix = "", *line1 = "", *line2 = "";
    Color accent, tab_fill, line1_c = UI_CREAM;
    char name[TTT_MAX_NICK + 1];
    float tab_w;

    if (a->kind == ALERT_NONE)
        return;
    r.y += slide;
    snprintf(name, sizeof name, "%s", a->foe[0] ? a->foe : "YOUR FOE");

    switch (a->kind) {
    case ALERT_YOU_DROPPED:
        tab = "CONNECTION LOST";
        accent = (Color){ 110, 98, 150, 255 };
        tab_fill = UI_CREAM;
        line1 = "LOST THE CONNECTION TO THE SERVER";
        line2 = a->mid_round ? "THE ROUND COUNTS AS A FORFEIT" : "";
        break;
    case ALERT_NO_SERVER:
        tab = "NO SERVER";
        accent = (Color){ 110, 98, 150, 255 };
        tab_fill = UI_CREAM;
        line1 = a->by_address ? "NO ANSWER FROM THAT ADDRESS" : "NO SERVER FOUND ON THIS NETWORK";
        line2 = a->by_address ? "CHECK THE --server ADDRESS" : "TRY --server IPV4:PORT";
        break;
    case ALERT_FOE_DROPPED:
        tab = "DISCONNECTED";
        accent = UI_CORAL;
        tab_fill = UI_CORAL;
        suffix = " DISCONNECTED";
        line1 = "YOU WIN THE ROUND BY FORFEIT";
        line1_c = UI_GOLD;
        break;
    case ALERT_FOE_LEFT:
        tab = "MATCH OVER";
        accent = UI_CORAL;
        tab_fill = UI_CORAL;
        suffix = " LEFT THE MATCH";
        line1 = "NO REMATCH THIS TIME";
        break;
    case ALERT_FOE_DECLINED:
        tab = "MATCH OVER";
        accent = UI_CORAL;
        tab_fill = UI_CORAL;
        suffix = " DIDN'T REMATCH";
        line1 = "THEY LET THE CLOCK RUN OUT";
        break;
    default: /* ALERT_FOE_NO_SHOW */
        tab = "CALLED OFF";
        accent = UI_CORAL;
        tab_fill = UI_CORAL;
        suffix = " DIDN'T ACCEPT";
        line1 = "THE MATCH WAS CALLED OFF";
        break;
    }

    DrawRectangleRec(backdrop_view(), fade((Color){ 8, 4, 18, 255 }, 0.7f * in));
    ui_card(r, accent, 63.0f, a->time, in);
    tab_w = ui_snap(ui_measure_text(ui_font(), tab, 15.0f, 1.5f).x + 36.0f);   /* sized to its words */
    ui_tab((Rectangle){ cx - tab_w / 2.0f, r.y - 15.0f, tab_w, 27.0f }, tab_fill, tab, 15.0f,
           !foe_kind(a) ? UI_INK : WHITE, in);
    if (a->kind == ALERT_YOU_DROPPED)
        ui_shadow_text("YOU DISCONNECTED", cx, r.y + 17.0f, 30.0f, WHITE, in);
    else if (a->kind == ALERT_NO_SERVER)
        ui_shadow_text("NO SERVER FOUND", cx, r.y + 17.0f, 30.0f, WHITE, in);
    else
        headline(name, suffix, cx, r.y + 17.0f, r.width - 48.0f, in);

    if (!foe_kind(a) || a->kind == ALERT_FOE_DROPPED)
        draw_unplugged(cx, r.y + 87.0f, a->time, in);
    else
        draw_walkout(cx, r.y + 87.0f, a->time, in);

    ui_shadow_text(line1, cx, r.y + 165.0f, 14.0f, line1_c, in);
    if (line2[0])
        ui_shadow_text(line2, cx, r.y + 189.0f, 14.0f, UI_CORAL, in);
    else if (a->has_score)
        ui_shadow_text(TextFormat("FINAL SCORE  %d - %d%s", a->wins, a->losses,
                                  a->draws ? TextFormat("  (%d DRAW%s)", a->draws, a->draws == 1 ? "" : "S") : ""),
                       cx, r.y + 189.0f, 14.0f, DIM, in);

    {
        Rectangle b = main_button(a);
        b.y += slide;
        if (foe_kind(a)) {
            Rectangle m = menu_button();
            m.y += slide;
            ui_button(b, "FIND NEW FOE", ui_font(), 15.0f, NULL, GREEN_TOP, GREEN_BOT, in);
            ui_button(m, "MAIN MENU", ui_font(), 15.0f, NULL, PLUM_BTN_TOP, PLUM_BTN_BOT, in);
        } else {
            ui_button(b, "BACK TO TITLE", ui_font(), 15.0f, NULL, PLUM_BTN_TOP, PLUM_BTN_BOT, in);
        }
    }
    /* Foe alerts move on to the queue by themselves: the bar shows when. */
    if (foe_kind(a)) {
        float k = clamp01(1.0f - a->time / ALERT_AUTO_S);
        Rectangle bar = ui_snap_rect((Rectangle){ r.x + 24.0f, r.y + 303.0f, r.width - 48.0f, 6.0f });
        DrawRectangleRec((Rectangle){ bar.x - UI_PX, bar.y + UI_PX, bar.width, bar.height }, fade(UI_INK, in));
        DrawRectangleRec(bar, fade((Color){ 30, 24, 50, 230 }, in));
        DrawRectangleRec((Rectangle){ bar.x, bar.y, ui_snap(bar.width * k), bar.height }, fade(UI_GOLD, in));
    }
}
