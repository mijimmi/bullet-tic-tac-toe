#include "scenes/game.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "rlgl.h"

#include "audio/sfx.h"
#include "board.h"
#include "gfx/backdrop.h"
#include "gfx/fx.h"
#include "gfx/pieces.h"
#include "gfx/strikes.h"
#include "gfx/ui.h"
#include "protocol.h"

/* ---- Layout (640 x 720 canvas) ------------------------------------------------ */

static const Rectangle BOARD = {150, 141, 342, 342}; /* 114 game pixels a side, on the grid */
#define TURN_Y 494.0f
/* The two players' HUDs, fighting-game style in the bottom corners. */
#define HINT_Y 62.0f

static const Rectangle PANEL = {100, 138, 440, 348};

/* Running out of time: the clock bar flashes, then shatters this long after. */
#define SHATTER_AT 0.12f

/* The first moment of a round: the board's up, nobody's clock runs yet. */
#define GET_READY (TTT_GET_READY_MS / 1000.0f)
#define LOW_TIME 3.0f /* under this many seconds a clock turns red and shakes, and yours beats */
#define HEART_SLOW 1.2f   /* beats a second as it starts... */
#define HEART_FAST 3.2f   /* ...and as your clock hits zero */
#define HEART_PITCH 0.4f  /* the beat itself gets this much quicker by then */
#define HEART_DUB 0.215f  /* lub to dub in sfx_heartbeat.ogg, seconds */
#define CLOCK_RED (Color){255, 58, 66, 255}

/* ---- Helpers --------------------------------------------------------------------- */

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}
static float ease_out_cubic(float t)
{
    t = 1.0f - clamp01(t);
    return 1.0f - t * t * t;
}
static Color fade(Color c, float a)
{
    c.a = (unsigned char)((float)c.a * clamp01(a));
    return c;
}
static char other(char side)
{
    return side == 'X' ? 'O' : 'X';
}
static const char *dots(float time)
{
    return "..." + (3 - (int)(time * 2.0f) % 4);
}

static Rectangle cell_rect(int i)
{
    float w = BOARD.width / 3.0f, h = BOARD.height / 3.0f;
    return (Rectangle){BOARD.x + w * (float)(i % 3), BOARD.y + h * (float)(i / 3), w, h};
}

static Vector2 cell_center(int i)
{
    Rectangle c = cell_rect(i);
    return (Vector2){c.x + c.width / 2.0f, c.y + c.height / 2.0f};
}

/* The board's picture, for breaking it (2x the canvas, so it stays sharp). */
#define BOARD_PIC_SCALE 2.0f
static RenderTexture2D board_pic;

/* The HUDs' art, on a chunky pixel grid (text goes on top, crisp). */
#define HUD_PIX 3.0f
/* The HUDs sit in the canvas's bottom corners, or, in a wide window (full
 * screen), out toward the window's corners, up to HUD_SPREAD further. */
#define HUD_SPREAD 150.0f
static float hud_spread(void)
{
    float out = -backdrop_view().x; /* how much window there is left of the canvas */
    return floorf(fminf(fmaxf(out, 0.0f), HUD_SPREAD) / HUD_PIX) * HUD_PIX;
}
static Rectangle you_hud(void) { return (Rectangle){10 - hud_spread(), 574, 236, 139}; }
static Rectangle foe_hud(void) { return (Rectangle){394 + hud_spread(), 574, 236, 139}; }
#define YOU_HUD you_hud()
#define FOE_HUD foe_hud()
/* The strip the HUD layer covers: the window's width, the canvas's bottom. */
static Rectangle hud_band(void)
{
    Rectangle v = backdrop_view();
    float x = floorf(v.x / HUD_PIX) * HUD_PIX;
    return (Rectangle){x, 540, ceilf((v.x + v.width - x) / HUD_PIX) * HUD_PIX, 180};
}
#define HUD_BAND hud_band()
static fx_layer hud_layer;

/* A side's time left right now, in seconds. Only the side to move runs. */
static float time_left(const game_scene *g, char side)
{
    float left = side == 'X' ? g->x_left : g->o_left;
    float from = g->board_time > GET_READY ? g->board_time : GET_READY; /* clocks wait for GO */
    if (g->turn == side && g->time > from)
        left -= g->time - from;
    return left < 0.0f ? 0.0f : left;
}

/* A repeatable 0..1 for piece k of something. */
static float h01(int k, int salt)
{
    unsigned h = (unsigned)k * 2654435761u ^ (unsigned)salt * 2246822519u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return (float)(h & 0xffffu) / 65535.0f;
}

/* How hard a side's clock is running out: 0 until it's low, 1 at zero. */
static float clock_strain(const game_scene *g, char side)
{
    if (g->over || g->turn != side || g->time < GET_READY)
        return 0.0f;
    return clamp01(1.0f - time_left(g, side) / LOW_TIME);
}

/* A low clock's shake right now, in whole HUD pixels: a twitch now and then
 * at first, up to 2 pixels every way by the end. salt: the bar and the
 * digits each shake their own way. */
static void clock_shake(const game_scene *g, char side, int salt, int *dx, int *dy)
{
    float u = clock_strain(g, side), amp = 0.7f + 1.5f * u;
    int k = (int)(g->time * 30.0f);

    *dx = *dy = 0;
    if (u <= 0.0f)
        return;
    *dx = (int)roundf((h01(k, salt) * 2.0f - 1.0f) * amp);
    *dy = (int)roundf((h01(k, salt + 1) * 2.0f - 1.0f) * amp * 0.7f);
}

/* How many beats your heart is into your own clock running low, or -1 when
 * it isn't. It quickens from HEART_SLOW to HEART_FAST beats a second as the
 * clock runs out (this is the integral of that rising rate, so it speeds up
 * smoothly). Never for the foe's clock. */
static float heart_beats(const game_scene *g)
{
    float left, e;

    if (g->over || g->turn != g->you_side || g->time < GET_READY)
        return -1.0f;
    left = time_left(g, g->you_side);
    if (left >= LOW_TIME || left <= 0.0f)
        return -1.0f;
    e = LOW_TIME - left;
    return HEART_SLOW * e + (HEART_FAST - HEART_SLOW) * e * e / (2.0f * LOW_TIME);
}

/* Your heartbeat while your own clock runs low: 0 at rest, up to 1 on a
 * beat. A soft "lub" then a hard "dub", in time with the sound. urgency, if
 * given, goes 0 -> 1 as the clock runs out. */
static float heartbeat(const game_scene *g, float *urgency)
{
    float phase = heart_beats(g), u = clock_strain(g, g->you_side), f, beat, dub;

    if (urgency)
        *urgency = 0.0f;
    if (phase < 0.0f)
        return 0.0f;
    f = phase - floorf(phase);
    dub = HEART_DUB / (1.0f + HEART_PITCH * u) * (HEART_SLOW + (HEART_FAST - HEART_SLOW) * u);   /* in beats */
    beat = 0.65f * expf(-f * 22.0f);                       /* lub */
    if (f > dub)
        beat += expf(-(f - dub) * 22.0f);                  /* dub */
    if (urgency)
        *urgency = u;
    return clamp01(beat);
}

/* The heartbeat on screen: red bands pulsing in from the window's edges,
 * stepped like pixel art, stronger as the clock runs down. Drawn over the
 * backdrop, under the board and HUDs, so nothing gets hard to read. */
static void draw_heartbeat(const game_scene *g)
{
    float u, p = heartbeat(g, &u), amp;
    Rectangle v = backdrop_view();
    const int BANDS = 6;
    const float STEP = 4.0f * UI_PX;
    int i;

    if (p <= 0.0f)
        return;
    amp = p * (0.30f + 0.45f * u);
    v = ui_snap_rect(v);
    for (i = 0; i < BANDS; i++) {
        float k = 1.0f - (float)i / (float)BANDS, d = STEP * (float)i;
        Color c = fade((Color){200, 18, 54, 255}, amp * k * k);
        DrawRectangleRec((Rectangle){v.x, v.y + d, v.width, STEP}, c);                              /* top */
        DrawRectangleRec((Rectangle){v.x, v.y + v.height - d - STEP, v.width, STEP}, c);            /* bottom */
        DrawRectangleRec((Rectangle){v.x + d, v.y + STEP * i, STEP, v.height - 2.0f * d}, c);       /* left */
        DrawRectangleRec((Rectangle){v.x + v.width - d - STEP, v.y + d, STEP, v.height - 2.0f * d}, c); /* right */
    }
}

/* Can the mouse play a move right now? */
static int can_move(const game_scene *g)
{
    return !g->over && g->time >= GET_READY && (g->turn == 'X' || g->turn == 'O') &&
           (g->both_sides || g->turn == g->you_side);
}

/* Seconds since the rematch choice opened (< 0 while the final board shows). */
static float since_panel(const game_scene *g)
{
    return g->time - g->over_time - TTT_ROUND_END_MS / 1000.0f;
}

/* The panel's buttons: REMATCH and FIND NEW FOE side by side, or FIND NEW FOE
 * alone once the match is over. */
static Rectangle rematch_button(void)
{
    return (Rectangle){PANEL.x + 24, PANEL.y + 222, 186, 54};
}
static Rectangle leave_button(const game_scene *g)
{
    if (g->set_over)
        return (Rectangle){PANEL.x + (PANEL.width - 220) / 2.0f, PANEL.y + 222, 220, 54};
    return (Rectangle){PANEL.x + PANEL.width - 24 - 186, PANEL.y + 222, 186, 54};
}

/* ---- Lifecycle ----------------------------------------------------------------- */

void game_begin(game_scene *g, char you_side, int round, int both_sides)
{
    int wins = g->wins, losses = g->losses, draws = g->draws, i;

    memset(g, 0, sizeof *g);
    if (round > 1) { /* same match: the score carries on */
        g->wins = wins;
        g->losses = losses;
        g->draws = draws;
    }
    g->gained = -1;
    g->you_side = you_side;
    g->round = round < 1 ? 1 : round;
    g->both_sides = both_sides;
    strcpy(g->cells, ".........");
    g->turn = 'X';
    g->x_left = g->o_left = TTT_CLOCK_MS / 1000.0f;
    for (i = 0; i < 9; i++)
        g->placed_at[i] = -1.0f;
    strikes_reset();
}

void game_on_message(game_scene *g, const net_message *msg)
{
    switch (msg->code) {
    case TTT_EV_BOARD: {
        /* "BOARD <cells> <turn> <x_ms> <o_ms>" */
        char cells[16], turn;
        int x_ms, o_ms, i;
        if (sscanf(msg->text, "BOARD %15s %c %d %d", cells, &turn, &x_ms, &o_ms) != 4 ||
            strlen(cells) != 9)
            return;
        for (i = 0; i < 9; i++)
            if (cells[i] != '.' && g->cells[i] == '.') {
                g->placed_at[i] = g->time;
                strikes_mark(cells[i], cell_rect(i)); /* cut in, or hammered in */
            }
        memcpy(g->cells, cells, 10);
        g->turn = turn;
        g->x_left = (float)x_ms / 1000.0f;
        g->o_left = (float)o_ms / 1000.0f;
        g->board_time = g->time;
        break;
    }
    case TTT_EV_RESULT: {
        /* "RESULT <WIN|LOSS|DRAW> <reason> <new_rating> <delta>" */
        char outcome[8], reason[16];
        ttt_board b;
        if (sscanf(msg->text, "RESULT %7s %15s", outcome, reason) != 2)
            return;
        g->over = 1;
        g->over_time = g->time;
        g->turn = '-';
        strcpy(g->reason, reason);
        g->winner = strcmp(outcome, "WIN") == 0    ? g->you_side
                    : strcmp(outcome, "LOSS") == 0 ? other(g->you_side)
                                                   : 0;
        g->has_line = ttt_board_from_string(&b, g->cells, '-') &&
                      ttt_board_winning_line(&b, g->line) != TTT_EMPTY;
        /* The winner breaks the board along the line. */
        if (g->has_line && g->winner && strcmp(reason, "LINE") == 0)
            strikes_finish(g->winner, cell_center(g->line[0]), cell_center(g->line[2]), BOARD);
        break;
    }
    case TTT_EV_SET: {
        /* "SET <your_wins> <opp_wins> <draws> <over 0|1>" */
        int w, l, d, over;
        if (sscanf(msg->text, "SET %d %d %d %d", &w, &l, &d, &over) != 4)
            return;
        g->gained = w > g->wins ? 0 : l > g->losses ? 1 : d > g->draws ? 2 : -1;
        g->wins = w;
        g->losses = l;
        g->draws = d;
        g->set_over = over;
        break;
    }
    case TTT_EV_OPP_REMATCH:
        g->foe_rematch = 1;
        break;
    default:
        break;
    }
}

/* The sounds that go with the clock, from the moment before this frame to now. */
static void clock_sounds(const game_scene *g, float before, float beats_before)
{
    const float COUNT[2] = {0.05f, 0.65f}; /* GET READY: tick, tick, GO! */
    float beats = heart_beats(g);
    int i;

    for (i = 0; i < 2; i++)
        if (before < COUNT[i] && g->time >= COUNT[i])
            sfx_play(SFX_TICK);
    if (before < GET_READY && g->time >= GET_READY)
        sfx_play(SFX_GO);
    if (beats >= 0.0f && (beats_before < 0.0f || floorf(beats) > floorf(beats_before))) /* on each heartbeat */
        sfx_play_at(SFX_HEARTBEAT, 0.8f + 0.4f * clock_strain(g, g->you_side),
                    1.0f + HEART_PITCH * clock_strain(g, g->you_side));
    if (g->over && strcmp(g->reason, "TIMEOUT") == 0 && before < g->over_time + SHATTER_AT &&
        g->time >= g->over_time + SHATTER_AT)
        sfx_play(SFX_CLOCK_SMASH);
}

game_action game_update(game_scene *g, float dt, int *cell)
{
    Vector2 mouse = GetMousePosition();
    int hand = 0, i;
    game_action act = GAME_NONE;
    float before = g->time, beats_before = heart_beats(g), panel_before = since_panel(g);

    g->time += dt;
    strikes_update(dt);
    clock_sounds(g, before, beats_before);
    if (g->over && !g->hide_panel && panel_before < 0.0f && since_panel(g) >= 0.0f) /* the panel says who won */
        sfx_play(g->winner == 0 ? SFX_DRAW : g->winner == g->you_side ? SFX_WIN : SFX_LOSE);

    if (can_move(g)) {
        for (i = 0; i < 9; i++) {
            if (g->cells[i] != '.' || !CheckCollisionPointRec(mouse, cell_rect(i)))
                continue;
            hand = 1;
            /* On press, not release: every hundredth counts. */
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                *cell = i;
                act = GAME_MOVE;
            }
        }
    } else if (g->over && since_panel(g) >= 0.0f && g->chose != GAME_LEAVE) {
        if (!g->set_over && !g->chose) {
            hand |= CheckCollisionPointRec(mouse, rematch_button());
            if (ui_pressed(rematch_button())) {
                g->chose = GAME_REMATCH;
                act = GAME_REMATCH;
            }
        }
        hand |= CheckCollisionPointRec(mouse, leave_button(g));
        if (act == GAME_NONE && ui_pressed(leave_button(g))) {
            g->chose = GAME_LEAVE;
            act = GAME_LEAVE;
        }
    }
    SetMouseCursor(hand ? MOUSE_CURSOR_POINTING_HAND : MOUSE_CURSOR_DEFAULT);
    return act;
}

/* ---- Drawing --------------------------------------------------------------------- */

/* ---- HUDs ------------------------------------------------------------------------
 * Each HUD is laid out in HUD pixels (HUD_PIX canvas pixels each), mirrored
 * for the right-hand one. The art goes in hud_layer; text is drawn over it. */

#define HW 79 /* HUD size, in HUD pixels */
#define HH 46   /* tall enough for name, record, timer and bar with a gap between each */
#define HUD_SLANT 6 /* the inner edge leans in by this much from top to bottom */

typedef struct {
    int x, y, dir; /* top-left in HUD pixels; dir +1 left HUD, -1 right */
} hud_geo;

static hud_geo hud_at(Rectangle r, int dir)
{
    return (hud_geo){(int)((r.x - HUD_BAND.x) / HUD_PIX + 0.5f), (int)((r.y - HUD_BAND.y) / HUD_PIX + 0.5f), dir};
}

/* Left pixel of something w wide, off pixels in from the HUD's outer edge. */
static int hx(hud_geo h, int off, int w)
{
    return h.dir > 0 ? h.x + off : h.x + HW - off - w;
}

/* HUD pixel -> canvas. */
static float cvx(float px) { return HUD_BAND.x + px * HUD_PIX; }
static float cvy(float py) { return HUD_BAND.y + py * HUD_PIX; }

static void px_rect(int x, int y, int w, int h, Color c)
{
    if (w > 0 && h > 0)
        DrawRectangle(x, y, w, h, c);
}

/* Row j of a slanted shape: how far its inner end has pulled in. */
static int lean_at(int j, int rows, int slant)
{
    return rows > 1 ? (j * slant + (rows - 1) / 2) / (rows - 1) : 0;
}

/* A slanted slab: off..off+w from the outer edge, rows y..y+rows. Fill,
 * then (optionally) a 1-pixel border and a lit top row. */
static void px_slab(hud_geo h, int off, int w, int y, int rows, int slant, Color fill, Color edge,
                    Color top, int round)
{
    int j, prev_in = 0;
    for (j = 0; j < rows; j++) {
        int in = lean_at(j, rows, slant);
        int cut = round && (j == 0 || j == rows - 1); /* nip the outer corners */
        int x = hx(h, off + cut, w - in - cut);
        int ww = w - in - cut;
        px_rect(x, y + j, ww, 1, (j == 0 || j == rows - 1) && edge.a ? edge : fill);
        if (edge.a && j > 0 && j < rows - 1) {
            int step = in - prev_in; /* where the slant steps in, the edge runs across */
            if (h.dir > 0) {
                px_rect(x, y + j, 1, 1, edge);
                px_rect(x + ww - 1, y + j, 1 + step, 1, edge);
            } else {
                px_rect(x - step, y + j, 1 + step, 1, edge);
                px_rect(x + ww - 1, y + j, 1, 1, edge);
            }
        }
        prev_in = in;
        if (top.a && j == 1)
            px_rect(x + 1, y + j, ww - 2, 1, top);
    }
}

/* 7x7 pixel marks for the badge. */
static const char *const PX_X[7] = {"##...##", "###.###", ".#####.", "..###..", ".#####.", "###.###", "##...##"};
static const char *const PX_O[7] = {"..###..", ".#####.", "##...##", "##...##", "##...##", ".#####.", "..###.."};

static void px_mark(char side, int x, int y, Color body, Color light, Color deep)
{
    const char *const *m = side == 'X' ? PX_X : PX_O;
    int i, j;
    for (j = 0; j < 7; j++)
        for (i = 0; i < 7; i++)
            if (m[j][i] == '#')
                px_rect(x + i + 1, y + j + 1, 1, 1, deep);
    for (j = 0; j < 7; j++)
        for (i = 0; i < 7; i++)
            if (m[j][i] == '#') {
                int lit = (j == 0 || m[j - 1][i] != '#') && i < 5; /* top edges catch the light */
                px_rect(x + i, y + j, 1, 1, lit ? light : body);
            }
}

/* ---- Round lights: one per round needed to take the match, over each HUD,
 * filling from the inner end like a fighting game's round counter. */

#define PIP 7     /* a light's size, in HUD pixels */
#define PIP_GAP 3

static const char *const PX_PIP[PIP] = {"..###..", ".#####.", "#######", "#######", "#######", ".#####.", "..###.."};

/* Top-left of light i (0 = innermost), in HUD pixels. */
static void pip_at(hud_geo h, int i, int *x, int *y)
{
    *x = hx(h, HW - 4 - PIP - i * (PIP + PIP_GAP), PIP);
    *y = h.y - PIP - 2;
}

/* How bright the newest light flares: it pops on just after the round is won. */
static float pip_flare(const game_scene *g, char side, int i, int won)
{
    float k;
    if (!g->over || g->winner != side || i != won - 1)
        return 0.0f;
    k = g->time - g->over_time - 0.55f;
    return k < 0.0f ? -1.0f : fx_clamp01(1.0f - k / 0.6f); /* -1: not lit yet */
}

static void hud_pips(const game_scene *g, hud_geo h, char side, int won)
{
    static const Color RIM_ON = {150, 86, 18, 255}, BODY_ON = {255, 196, 80, 255}, HOT = {255, 244, 200, 255};
    static const Color RIM_OFF = {30, 22, 38, 255}, BODY_OFF = {44, 34, 66, 255}, SHINE_OFF = {70, 58, 100, 255};
    int i, x, y, a, b;

    for (i = 0; i < TTT_SET_WINS_NEEDED; i++) {
        float flare = pip_flare(g, side, i, won);
        int lit = i < won && flare >= 0.0f;
        pip_at(h, i, &x, &y);
        for (b = 0; b < PIP; b++) /* shadow */
            for (a = 0; a < PIP; a++)
                if (PX_PIP[b][a] == '#')
                    px_rect(x + a - 1, y + b + 1, 1, 1, UI_INK);
        for (b = 0; b < PIP; b++)
            for (a = 0; a < PIP; a++) {
                int rim, core, shine;
                Color c;
                if (PX_PIP[b][a] != '#')
                    continue;
                rim = a == 0 || b == 0 || a == PIP - 1 || b == PIP - 1 || PX_PIP[b - 1][a] != '#' ||
                      PX_PIP[b + 1][a] != '#' || PX_PIP[b][a - 1] != '#' || PX_PIP[b][a + 1] != '#';
                core = a >= 2 && a <= 4 && b >= 2 && b <= 4;
                shine = (a == 2 && b == 1) || (a == 1 && b == 2);
                if (lit) {
                    c = rim ? RIM_ON : (core || shine ? HOT : BODY_ON);
                    if (flare > 0.0f)
                        c = fx_mix(c, WHITE, flare);
                } else {
                    c = rim ? RIM_OFF : (shine ? SHINE_OFF : BODY_OFF);
                }
                px_rect(x + a, y + b, 1, 1, c);
            }
    }
}

/* Soft light round the lit ones, over the pixels. */
static void hud_pip_glow(const game_scene *g, Rectangle r, int dir, char side, int won)
{
    hud_geo h = hud_at(r, dir);
    int i, x, y;
    BeginBlendMode(BLEND_ADDITIVE);
    for (i = 0; i < won && i < TTT_SET_WINS_NEEDED; i++) {
        float flare = pip_flare(g, side, i, won), pulse = 0.85f + 0.15f * sinf(g->time * 4.0f + (float)i);
        Vector2 c;
        if (flare < 0.0f)
            continue;
        pip_at(h, i, &x, &y);
        c = (Vector2){cvx((float)x + PIP / 2.0f), cvy((float)y + PIP / 2.0f)};
        DrawCircleGradient((int)c.x, (int)c.y, 20.0f + 40.0f * flare, fade((Color){255, 180, 60, 255}, 0.35f * pulse + 0.5f * flare),
                           fade((Color){255, 180, 60, 255}, 0.0f));
    }
    EndBlendMode();
}

/* One HUD's art: the slab, the side badge, the name plate and the clock bar. */
static void hud_art(const game_scene *g, Rectangle r, int dir, char side, int won)
{
    hud_geo h = hud_at(r, dir);
    int active = !g->over && g->turn == side && g->time >= GET_READY;
    int flagged = g->over && strcmp(g->reason, "TIMEOUT") == 0 && g->winner == other(side);
    float left = time_left(g, side), frac = left / (TTT_CLOCK_MS / 1000.0f);

    hud_pips(g, h, side, won);
    int low = left < LOW_TIME && (active || flagged);
    int blink = low && (fmodf(g->time, 0.5f) < 0.25f || flagged);
    int on = active && fmodf(g->time, 0.6f) < 0.3f; /* the active HUD's edge flickers bright */
    Color col = pieces_side_color(side), dark = pieces_side_dark(side);
    Color light = fx_mix(col, WHITE, 0.55f), deep = fx_mix(dark, BLACK, 0.5f);
    Color edge = active ? (on ? light : col) : fx_alpha(col, 0.55f);
    Color slab = {16, 11, 30, 240}, slab_lit = {26, 18, 46, 240};
    int i, j;

    /* Slab and its shadow. */
    {
        hud_geo s = h;
        s.x -= 1;
        s.y += 1;
        px_slab(s, 0, HW, s.y, HH, HUD_SLANT, UI_INK, BLANK, BLANK, 1);
    }
    px_slab(h, 0, HW, h.y, HH, HUD_SLANT, slab, edge, BLANK, 1);
    /* Dithered sheen across the top, fading down. */
    for (j = 3; j < 14; j++) {
        int in = lean_at(j, HH, HUD_SLANT);
        int step = j < 7 ? 2 : (j < 11 ? 3 : 4);
        for (i = 1; i < HW - in - 1; i++)
            if ((i + j) % step == 0 && (j % 2 == 0 || step == 2))
                px_rect(hx(h, i, 1), h.y + j, 1, 1, slab_lit);
    }
    /* A band of the side's color across the top, lit along its upper row. */
    for (j = 0; j < 4; j++) {
        int in = lean_at(j, HH, HUD_SLANT), cut = j == 0;
        px_rect(hx(h, cut, HW - in - 2 * cut), h.y + j, HW - in - 2 * cut, 1,
                j == 1 ? (active ? light : fx_mix(col, WHITE, 0.25f)) : edge);
    }

    /* The badge: a pixel diamond with the side's mark in it. */
    {
        int cx = hx(h, 11, 1), cy = h.y + 14, rad = 9;
        Color bord = active ? (on ? WHITE : light) : col;
        for (j = -rad - 1; j <= rad + 1; j++) { /* shadow */
            int half = rad + 1 - abs(j);
            px_rect(cx - half - 1, cy + j + 1, 2 * half + 1, 1, UI_INK);
        }
        for (j = -rad; j <= rad; j++) {
            int half = rad - abs(j);
            px_rect(cx - half, cy + j, 2 * half + 1, 1, dark);
            px_rect(cx - half, cy + j, 1, 1, j < 0 ? light : bord);
            px_rect(cx + half, cy + j, 1, 1, bord);
        }
        px_rect(cx, cy - rad, 1, 1, light);
        px_rect(cx, cy + rad, 1, 1, bord);
        /* An inner shine on the upper-left facet. */
        for (j = -rad + 3; j < -1; j++)
            px_rect(cx - (rad - abs(j)) + 2, cy + j, 1, 1, fx_alpha(light, 0.5f));
        px_mark(side, cx - 3, cy - 3, col, light, deep);
    }

    /* The name plate, slanted like the slab. */
    px_slab(h, 23, HW - 26, h.y + 6, 9, 3, dark, edge, fx_alpha(light, 0.6f), 1);

    /* The clock bar: ten segments that empty toward the outer edge. Ran
     * out? It flashes white, then it's gone (its pieces: draw_bar_shards). */
    if (flagged && g->time - g->over_time >= SHATTER_AT) {
        int bx = hx(h, 3, HW - 12), bw = HW - 12, by = h.y + 38;
        /* Just jagged stubs left at each end of where it was. */
        px_rect(bx, by, 2, 5, fx_alpha(WHITE, 0.25f));
        px_rect(bx + 2, by + 1, 1, 2, fx_alpha(WHITE, 0.25f));
        px_rect(bx + bw - 2, by, 2, 5, fx_alpha(WHITE, 0.25f));
        px_rect(bx + bw - 3, by + 2, 1, 2, fx_alpha(WHITE, 0.25f));
    } else if (flagged && g->time - g->over_time >= 0.0f && g->over) {
        int bx = hx(h, 3, HW - 12), bw = HW - 12, by = h.y + 38;
        px_rect(bx - 1, by + 1, bw, 5, UI_INK);
        px_rect(bx, by, bw, 5, WHITE);
    } else {
        int bx = hx(h, 3, HW - 12), bw = HW - 12, by = h.y + 38, bh = 5;
        int segs = 10, inner = bw - 2, sx, sy;
        clock_shake(g, side, 20, &sx, &sy);
        bx += sx;
        by += sy;
        Color fill = blink ? CLOCK_RED : (active || low ? col : fx_alpha(col, 0.55f));
        Color fill_lit = blink ? fx_mix(CLOCK_RED, WHITE, 0.5f) : (active ? light : fx_alpha(light, 0.5f));
        px_rect(bx - 1, by + 1, bw, bh, UI_INK);
        px_rect(bx, by, bw, bh, (Color){10, 6, 18, 255});
        for (i = 0; i < segs; i++) {
            int s0 = 1 + i * inner / segs, s1 = 1 + (i + 1) * inner / segs - 1; /* 1-pixel gaps */
            float f = fx_clamp01((frac - (float)i / (float)segs) * (float)segs);
            int len = (int)((float)(s1 - s0) * f + 0.5f);
            int x = dir > 0 ? bx + s0 : bx + bw - s0 - len;
            px_rect(x, by + 1, len, bh - 2, fill);
            px_rect(x, by + 1, len, 1, fill_lit);
        }
        /* Frame: lit while it runs. */
        px_rect(bx, by, bw, 1, active ? edge : fx_alpha(WHITE, 0.2f));
        px_rect(bx, by + bh - 1, bw, 1, active ? edge : fx_alpha(WHITE, 0.2f));
        px_rect(bx, by, 1, bh, active ? edge : fx_alpha(WHITE, 0.2f));
        px_rect(bx + bw - 1, by, 1, bh, active ? edge : fx_alpha(WHITE, 0.2f));
    }

    /* Chevrons pointing in at the board while it's this one's move. */
    if (active) {
        int k;
        for (k = 0; k < 2; k++) {
            int lit = (int)(g->time * 6.0f) % 2 == k;
            int ax = hx(h, HW - 18 + k * 4, 3), ay = h.y + 27;
            Color c = lit ? light : fx_alpha(col, 0.6f);
            for (j = 0; j < 5; j++) {
                int d = 2 - abs(j - 2);
                px_rect(dir > 0 ? ax + d : ax + 2 - d, ay + j, 1, 1, c);
            }
        }
    }
}

/* The clock bar of whoever ran out of time, in pieces: chunks of its frame
 * and its empty slot flung up and out, falling, with a burst of sparks. */
static void draw_bar_shards(const game_scene *g, Rectangle r, int dir, char side)
{
    hud_geo h = hud_at(r, dir);
    float t = g->time - g->over_time - SHATTER_AT;
    Rectangle bar = {cvx((float)hx(h, 3, HW - 12)), cvy((float)h.y + 38.0f), (HW - 12) * HUD_PIX, 5 * HUD_PIX};
    float cx = bar.x + bar.width / 2.0f;
    Color col = pieces_side_color(side);
    int k;

    if (!g->over || strcmp(g->reason, "TIMEOUT") != 0 || g->winner != other(side) || t < 0.0f || t > 1.6f)
        return;
    if (t < 0.1f) /* the crack of it */
        DrawRectangleRec((Rectangle){bar.x - 6, bar.y - 6, bar.width + 12, bar.height + 12}, fade(WHITE, 1.0f - t / 0.1f));
    for (k = 0; k < 36; k++) {
        float u = ((float)k + h01(k, 1)) / 36.0f;
        float x0 = bar.x + bar.width * u, y0 = bar.y + bar.height * h01(k, 2);
        float away = (x0 - cx) / (bar.width / 2.0f);
        float vx = away * 150.0f + (h01(k, 3) - 0.5f) * 240.0f, vy = -(150.0f + 280.0f * h01(k, 4));
        float x = x0 + vx * t, y = y0 + vy * t + 0.5f * 1100.0f * t * t;
        float len = HUD_PIX * (float)(1 + (int)(h01(k, 5) * 2.99f));
        float ang = (h01(k, 6) - 0.5f) * 1100.0f * t;
        float a = clamp01(1.0f - (t - 0.8f) / 0.6f);
        int kind = k % 4;
        Color c = kind == 0 ? col : (kind == 1 ? (Color){10, 6, 18, 255} : (kind == 2 ? fx_mix(col, WHITE, 0.5f) : UI_CORAL));
        float th = kind == 1 ? len : HUD_PIX;
        DrawRectanglePro((Rectangle){x - 2, y + 2, len, th}, (Vector2){len / 2, th / 2}, ang, fade(UI_INK, a * 0.8f));
        DrawRectanglePro((Rectangle){x, y, len, th}, (Vector2){len / 2, th / 2}, ang, fade(c, a));
    }
    for (k = 0; k < 14 && t < 0.35f; k++) { /* sparks */
        float an = h01(k, 7) * 2.0f * PI, sp = 200.0f + 320.0f * h01(k, 8), q = t / 0.35f;
        Vector2 p0 = {bar.x + bar.width * h01(k, 9), bar.y + bar.height / 2.0f};
        Vector2 head = {p0.x + cosf(an) * sp * t, p0.y + sinf(an) * sp * t};
        Vector2 tail = {head.x - cosf(an) * 10.0f * (1.0f - q), head.y - sinf(an) * 10.0f * (1.0f - q)};
        DrawLineEx(tail, head, UI_PX, fade(k % 2 ? WHITE : UI_CORAL, 1.0f - q));
    }
}

float game_gray(const game_scene *g)
{
    float s, in, out;
    int draw = g->winner == 0 && strcmp(g->reason, "FULL") == 0;
    if (!g->over || !(draw || strcmp(g->reason, "TIMEOUT") == 0))
        return 0.0f;
    s = g->time - g->over_time;
    in = ease_out_cubic((s - 0.25f) / 0.5f);                       /* after the bar has burst */
    out = clamp01((s - TTT_ROUND_END_MS / 1000.0f) / 0.25f);      /* color back for the panel */
    return in * (1.0f - out);
}

/* One HUD's text, over its art. */
static const char *const TROPHY[7] = {"hhhhh", "#####", "#####", ".###.", "..#..", "..#..", ".###."};
static const Color TROPHY_COLORS[2] = {{255, 200, 92, 255}, {255, 236, 168, 255}};
static const ui_icon TROPHY_ICON = {TROPHY, 7, "#h", TROPHY_COLORS, "trophy"};

/* The record line under a name, in the small pixel font: a gold trophy and
 * the rating, then wins / losses / draws as a count and a colored letter
 * (3W 1L 0D). Centered on cx, top at y. */
static void hud_record(const player_profile *p, float cx, float y)
{
    static const Color LETTER_COL[3] = {{92, 200, 124, 255}, {236, 104, 104, 255}, {150, 140, 255, 255}};
    static const char *const LETTER[3] = {"W", "L", "D"};
    const float S = 15.0f, P = UI_PX;   /* small tier: capitals 14 px */
    Font f = ui_font();
    const char *rating = p->known ? TextFormat("%d", p->rating) : "-";
    char counts[3][8];
    float w, x;
    int i;

    snprintf(counts[0], sizeof counts[0], p->known ? "%d" : "-", p->wins);
    snprintf(counts[1], sizeof counts[1], p->known ? "%d" : "-", p->losses);
    snprintf(counts[2], sizeof counts[2], p->known ? "%d" : "-", p->draws);
    w = 10.0f + P + ui_measure_text(f, rating, S, 0).x;
    for (i = 0; i < 3; i++)
        w += 3 * P + ui_measure_text(f, counts[i], S, 0).x + 2.0f + ui_measure_text(f, LETTER[i], S, 0).x;
    x = ui_snap(cx - w / 2.0f);
    y = ui_snap(y);

    ui_icon_draw(&TROPHY_ICON, (Vector2){x, y}, 2.0f, 1.0f);   /* 2 px pixels, the small font's size */
    x += 5 * 2.0f + P;
    ui_draw_text(f, rating, (Vector2){x, y}, S, 0, UI_GOLD);
    x += ui_measure_text(f, rating, S, 0).x;
    for (i = 0; i < 3; i++) {
        x += 3 * P;   /* a clear gap between groups, a hair inside each */
        ui_draw_text(f, counts[i], (Vector2){x, y}, S, 0, UI_CREAM);
        x += ui_measure_text(f, counts[i], S, 0).x + 2.0f;
        ui_draw_text(f, LETTER[i], (Vector2){x, y}, S, 0, LETTER_COL[i]);
        x += ui_measure_text(f, LETTER[i], S, 0).x;
    }
}

static void hud_text(const game_scene *g, Rectangle r, int dir, const char *tag,
                     const player_profile *p, char side)
{
    hud_geo h = hud_at(r, dir);
    int active = !g->over && g->turn == side && g->time >= GET_READY;
    int flagged = g->over && strcmp(g->reason, "TIMEOUT") == 0 && g->winner == other(side);
    float left = time_left(g, side);
    float beat = side == g->you_side ? heartbeat(g, NULL) : 0.0f;
    /* Running low it goes red over the first second; yours lights up on each heartbeat. */
    Color tcol = flagged ? CLOCK_RED : ColorLerp(active ? WHITE : (Color){170, 160, 200, 255}, CLOCK_RED,
                                                 clamp01(clock_strain(g, side) * LOW_TIME));
    int sx, sy;
    tcol = ColorLerp(tcol, WHITE, 0.45f * beat);
    clock_shake(g, side, 30, &sx, &sy);
    float px0 = (float)hx(h, 23, HW - 26), pcx = cvx(px0 + (float)(HW - 26 - 3) / 2.0f);
    char nick[sizeof p->nick + 2];
    size_t n;

    /* The name, in the small pixel font to fit the plate; cut short with a dot if it's long. */
    snprintf(nick, sizeof nick, "%s", p->nick[0] ? p->nick : "-");
    for (n = strlen(nick); n > 1 && ui_measure_text(ui_font(), nick, 15.0f, 0).x > (HW - 30) * HUD_PIX; n--) {
        nick[n - 2] = '.';
        nick[n - 1] = '\0';
    }
    /* YOU / FOE over the HUD's outer end, level with the round lights, in white. */
    {
        float ts = 15.0f;
        Vector2 m = ui_measure_text(ui_font(), tag, ts, 0);
        float tx = dir > 0 ? cvx((float)h.x) + UI_PX : cvx((float)(h.x + HW)) - m.x - UI_PX;
        float ty = cvy((float)(h.y - PIP - 2)) + (PIP * HUD_PIX - ts) / 2.0f;
        ui_draw_text(ui_font(), tag, (Vector2){tx - 2.0f, ty + 2.0f}, ts, 0, UI_INK);
        ui_draw_text(ui_font(), tag, (Vector2){tx, ty}, ts, 0, WHITE);
    }
    ui_shadow_text(nick, pcx, cvy((float)h.y + 8.0f), 15.0f, WHITE, 1.0f);   /* rows 8-12 of the plate */
    hud_record(p, pcx, cvy((float)h.y + 17.0f));
    ui_shadow_text(TextFormat("%.2f", left), cvx((float)(hx(h, 3, HW - 12) + sx) + (HW - 12) / 2.0f), cvy((float)(h.y + sy) + 25.0f),
                   30.0f, tcol, 1.0f);
}

/* ---- The round banner --------------------------------------------------------------
 * A plaque hanging from a thin strip along the top of the window: flat
 * top joined to the strip, a gold rim down its sides, chamfered bottom
 * corners, the round in it. The deciding round says FINAL ROUND, in coral.
 * Drawn in 3-pixel blocks. */

#define BP 3.0f /* banner pixel */

static void bp_rect(float x0, float y0, int x, int y, int w, int h, Color c)
{
    if (w > 0 && h > 0)
        DrawRectangle((int)(x0 + (float)x * BP), (int)(y0 + (float)y * BP), (int)((float)w * BP), (int)((float)h * BP), c);
}

/* The plaque's shape shrunk by s pixels, rows 0..rows-1 below y0, plus
 * everything above y0 up to top (so it always meets the window's edge). */
static void bp_plaque(float x0, float y0, float top, int w, int rows, int cham, int s, Color c)
{
    int j;
    if (y0 > top)
        DrawRectangle((int)(x0 + (float)s * BP), (int)top, (int)((float)(w - 2 * s) * BP), (int)(y0 - top), c);
    for (j = 0; j < rows - s; j++) {
        int in = j + s - (rows - 1 - cham);
        if (in < 0)
            in = 0;
        bp_rect(x0, y0, in + s, j, w - 2 * (in + s), 1, c);
    }
}

static void draw_round_banner(const game_scene *g)
{
    int final = g->round >= TTT_SET_MAX_ROUNDS ||
                (g->wins == TTT_SET_WINS_NEEDED - 1 && g->losses == TTT_SET_WINS_NEEDED - 1);
    const char *text = final ? "FINAL ROUND" : TextFormat("ROUND %d", g->round);
    Color rim = final ? UI_CORAL : UI_GOLD;
    Color rim_hi = final ? (Color){255, 196, 180, 255} : (Color){255, 236, 168, 255};
    Color rim_sh = final ? (Color){150, 50, 60, 255} : (Color){150, 96, 30, 255};
    Rectangle v = backdrop_view();
    float size = 30.0f, tw = ui_measure_text(ui_font(), text, size, size / 10.0f).x;
    int rows = 17, cham = 5, w = (int)ceilf(tw / BP) + 14, strip = 4;
    float drop = -60.0f * (1.0f - ease_out_cubic(g->time / 0.35f)); /* lowers in as the round starts */
    float x0 = floorf((SCREEN_W - (float)w * BP) / 2.0f / BP) * BP, y0 = floorf(drop / BP) * BP;
    int i;

    /* The strip across the top of the window, lit along its lower edge. */
    DrawRectangle((int)v.x, (int)v.y, (int)v.width + 1, (int)(-v.y + strip * BP), (Color){14, 9, 26, 225});
    DrawRectangle((int)v.x, (int)(strip * BP), (int)v.width + 1, (int)BP, fade(rim, 0.55f));
    DrawRectangle((int)v.x, (int)((strip + 1) * BP), (int)v.width + 1, (int)BP, fade(UI_INK, 0.8f));

    /* The plaque: shadow, rim, then its dark face. */
    bp_plaque(x0 - BP, y0 + BP, v.y, w, rows, cham, 0, UI_INK);
    bp_plaque(x0, y0 + BP, v.y, w, rows, cham, 0, rim_sh);
    bp_plaque(x0, y0, v.y, w, rows, cham, 0, rim);
    bp_plaque(x0, y0, v.y, w, rows, cham, 1, rim_hi);
    bp_plaque(x0, y0, v.y, w, rows, cham, 2, (Color){20, 12, 34, 255});
    bp_plaque(x0, y0, v.y, w, rows, cham, 3, (Color){30, 20, 48, 255});
    /* Where it joins the strip: little gold shoulders on each side. */
    for (i = 0; i < 3; i++) { /* a stepped fillet under the strip, against each side */
        bp_rect(x0, 0.0f, -(3 - i), strip + 1 + i, 3 - i, 1, i == 0 ? rim : rim_sh);
        bp_rect(x0, 0.0f, w, strip + 1 + i, 3 - i, 1, i == 0 ? rim : rim_sh);
    }
    /* A row of stitches near the bottom, and a stud in each chamfer. */
    for (i = cham + 4; i < w - cham - 4; i += 3)
        bp_rect(x0, y0, i, rows - 4, 1, 1, fade(rim, 0.5f));
    bp_rect(x0, y0, 3, rows - 4, 1, 1, rim_hi);
    bp_rect(x0, y0, w - 4, rows - 4, 1, 1, rim_hi);

    ui_shadow_text(text, SCREEN_W / 2.0f, y0 + (float)(rows - 2) * BP / 2.0f - size / 2.0f + 2.0f, size,
                   final ? UI_CORAL : UI_GOLD, 1.0f);
}

/* The opening moment: the board shows, the clocks wait, a countdown says when. */
static void draw_get_ready(const game_scene *g)
{
    float t = g->time;
    float cy = BOARD.y + BOARD.height / 2.0f;
    if (t < GET_READY) {
        float k = t / GET_READY, in = ease_out_cubic(t / 0.2f);
        float pop = 1.0f - ease_out_cubic(t / 0.2f); /* lands big, settles */
        DrawRectangleRec(BOARD, fade((Color){10, 6, 20, 255}, 0.8f * in));
        ui_shadow_text("GET READY", SCREEN_W / 2.0f, cy - 34.0f - 8.0f * pop, 40.0f + 20.0f * pop, UI_GOLD, in);
        /* A bar running out with the moment. */
        DrawRectangleRec((Rectangle){BOARD.x + 60, cy + 56, BOARD.width - 120, 8}, fade(UI_INK, in));
        DrawRectangleRec((Rectangle){BOARD.x + 60, cy + 56, (BOARD.width - 120) * (1.0f - k), 8},
                         fade(UI_GOLD, in));
        ui_shadow_text(g->both_sides ? "X MOVES FIRST"
                                     : (g->you_side == 'X' ? "YOU MOVE FIRST" : "FOE MOVES FIRST"),
                       SCREEN_W / 2.0f, cy + 76.0f, 12.0f, UI_CREAM, in);
    } else if (t < GET_READY + 0.5f) {
        float k = (t - GET_READY) / 0.5f;
        ui_shadow_text("GO!", SCREEN_W / 2.0f, cy - 40.0f - 10.0f * k, 72.0f + 30.0f * k, UI_GOLD, 1.0f - k);
    }
}

static void draw_board(const game_scene *g)
{
    Vector2 mouse = GetMousePosition();
    int i;

    pieces_draw_board(BOARD, 1.0f);

    /* The border lights up in the color of whoever is to move: a chunky
     * pixel frame, pulsing, brighter once their clock is running. */
    if (!g->over && (g->turn == 'X' || g->turn == 'O')) {
        Color col = pieces_side_color(g->turn);
        float run = g->time >= GET_READY ? 1.0f : 0.45f;
        float pulse = 0.5f + 0.5f * sinf(g->time * 6.0f);
        Rectangle o = {BOARD.x - 6, BOARD.y - 6, BOARD.width + 12, BOARD.height + 12};
        DrawRectangleLinesEx((Rectangle){o.x - 6, o.y - 6, o.width + 12, o.height + 12}, 3.0f,
                             fade(col, (0.15f + 0.2f * pulse) * run));
        DrawRectangleLinesEx(o, 6.0f, fade(col, (0.75f + 0.25f * pulse) * run));
        DrawRectangleLinesEx((Rectangle){o.x, o.y, o.width, 3.0f}, 3.0f,
                             fade(WHITE, 0.35f * pulse * run)); /* lit top edge */
        /* Pixel corner caps. */
        for (i = 0; i < 4; i++) {
            float cx = i % 2 ? o.x + o.width - 12 : o.x, cy = i / 2 ? o.y + o.height - 12 : o.y;
            DrawRectangleRec((Rectangle){cx, cy, 12, 12}, fade(fx_mix(col, WHITE, 0.4f), run));
            DrawRectangleRec((Rectangle){cx + 3, cy + 3, 6, 6}, fade(col, run));
        }
    }

    for (i = 0; i < 9; i++) {
        Rectangle c = cell_rect(i);
        if (g->cells[i] == 'X' || g->cells[i] == 'O') {
            float pop =
                g->placed_at[i] < 0.0f ? 1.0f : ease_out_cubic((g->time - g->placed_at[i]) / 0.12f);
            float scale = 1.25f - 0.25f * pop;
            int dim = g->has_line && i != g->line[0] && i != g->line[1] && i != g->line[2];
            pieces_draw_mark(g->cells[i], c, scale, g->placed_at[i] < 0.0f ? 1.0f : pop);
            /* Marks off the winning line sink back under a dark veil (fading the
             * mark itself would show the board through each of its layers). */
            if (dim)
                DrawRectangleRec((Rectangle){c.x + 6, c.y + 6, c.width - 12, c.height - 12},
                                 fade((Color){14, 10, 26, 255}, 0.6f));
        } else if (can_move(g) && CheckCollisionPointRec(mouse, c)) {
            /* Preview the move under the mouse. */
            pieces_draw_mark(g->turn, c, 1.0f, 0.3f);
        }
    }
    /* No line drawn across a win: the winner cuts or smashes along it (strikes.c). */
}

static const char *reason_text(const game_scene *g)
{
    if (strcmp(g->reason, "LINE") == 0)
        return TextFormat("%c GOT THREE IN A ROW", g->winner);
    if (strcmp(g->reason, "FULL") == 0)
        return "THE BOARD IS FULL";
    if (strcmp(g->reason, "TIMEOUT") == 0)
        return TextFormat("%c RAN OUT OF TIME", other(g->winner));
    if (strcmp(g->reason, "FORFEIT") == 0)
        return TextFormat("%c LEFT THE MATCH", other(g->winner));
    return "";
}

/* ---- The +1 on the score the round added to ----
 * t = seconds since the panel opened. Before SCORE_HIT the tile shows the
 * old count and shivers; at SCORE_HIT it ticks up with a bounce, a white
 * flash, a burst of pixels and a ring, and a big +1 floats away. */
#define SCORE_HIT 0.55f

static void score_burst(Vector2 c, Color col, float t, float a)
{
    int i;
    if (t < 0.0f || t > 0.8f)
        return;
    fx_seed(77);
    for (i = 0; i < 16; i++) {
        float ang = fx_range(-PI, 0.15f) - 0.15f, sp = fx_range(150.0f, 300.0f);
        float life = fx_range(0.45f, 0.8f), k = t / life, sz = (i % 3 == 0 ? 2.0f : 1.0f) * UI_PX;
        Color c2 = i % 3 == 0 ? WHITE : (i % 3 == 1 ? col : ColorLerp(col, WHITE, 0.5f));
        float x, y;
        if (k >= 1.0f)
            continue;
        x = c.x + cosf(ang) * sp * t;
        y = c.y + sinf(ang) * sp * t + 520.0f * t * t;
        DrawRectangleRec((Rectangle){ui_snap(x), ui_snap(y), sz, sz}, fade(c2, a * (1.0f - k * k)));
    }
}

static void draw_score_tile(Rectangle t, int n, const char *label, Color c, int gained, float s, float a)
{
    float k = s - SCORE_HIT, cx = t.x + t.width / 2.0f, lift = 0.0f;
    Color num = c;

    if (gained && k < 0.0f) {
        n = n > 0 ? n - 1 : 0;
        if (k > -0.22f)   /* a shiver before it ticks */
            t.x += ((int)(s * 40.0f) % 2 ? UI_PX : -UI_PX);
    }
    if (gained && k >= 0.0f) {
        float ring = clamp01(k / 0.35f), grow = ui_snap(18.0f * ease_out_cubic(ring));
        lift = ui_snap(12.0f * expf(-k * 6.0f) * fabsf(cosf(k * 12.0f)));
        num = ColorLerp(WHITE, c, clamp01(k / 0.35f));
        if (ring < 1.0f)
            DrawRectangleLinesEx((Rectangle){t.x - grow, t.y - grow, t.width + 2 * grow, t.height + 2 * grow}, UI_PX,
                                 fade(c, a * (1.0f - ring)));
    }
    ui_well(t, c, a);
    if (gained && k >= 0.0f) {   /* the tile stays lit */
        Rectangle o = ui_snap_rect(t);
        DrawRectangleLinesEx((Rectangle){o.x - UI_PX, o.y - UI_PX, o.width + 2 * UI_PX, o.height + 2 * UI_PX}, UI_PX,
                             fade(c, a * (0.6f + 0.4f * clamp01(1.0f - k / 0.5f))));
        DrawRectangleRec(o, fade(c, a * 0.10f * (0.6f + 0.4f * sinf(s * 4.0f))));
    }
    ui_shadow_text(TextFormat("%d", n), cx, t.y + 18.0f - lift, 30.0f, num, a);
    ui_shadow_text(label, cx, t.y + 54.0f, 14.0f, (Color){200, 190, 230, 255}, a);

    if (gained && k >= 0.0f) {
        float rise = 18.0f * ease_out_cubic(clamp01(k / 0.9f));
        float pop = 1.0f - ease_out_cubic(clamp01(k / 0.2f));
        float fa = a * clamp01((1.15f - k) / 0.4f);
        score_burst((Vector2){cx, t.y + 30.0f}, c, k, a);
        if (fa > 0.0f)
            ui_shadow_text("+1", t.x + t.width - 9.0f, t.y - 15.0f - rise - 10.0f * pop, 40.0f + 24.0f * pop,
                           ColorLerp(WHITE, c, 0.35f), fa);
    }
}

/* "<name> WINS" with their mark beside it, shrunk to fit the panel. */
/* 9x9 pixel X and O for headlines, drawn at the game's pixel size. */
static const char *const MINI_X[9] = {".##...##.", "#ll#.#ll#", "#fff#fff#", ".#fffff#.", "..#fff#..",
                                      ".#fffff#.", "#fff#fff#", "#ff#.#ff#", ".##...##."};
static const char *const MINI_O[9] = {"..#####..", ".#lllll#.", "#ff###ff#", "#f#...#f#", "#f#...#f#",
                                      "#f#...#f#", "#ff###ff#", ".#fffff#.", "..#####.."};

static const Color MINI_X_COLORS[3] = {{30, 22, 38, 255}, {255, 104, 112, 255}, {255, 180, 170, 255}};
static const Color MINI_O_COLORS[3] = {{30, 22, 38, 255}, {132, 118, 255, 255}, {206, 198, 255, 255}};
static const ui_icon MINI_X_ICON = {MINI_X, 9, "#fl", MINI_X_COLORS, "mark_x_small"};
static const ui_icon MINI_O_ICON = {MINI_O, 9, "#fl", MINI_O_COLORS, "mark_o_small"};

int game_export_icons(const char *dir)
{
    return ui_icon_export(&TROPHY_ICON, dir) && ui_icon_export(&MINI_X_ICON, dir) && ui_icon_export(&MINI_O_ICON, dir);
}

static void draw_mini_mark(char side, Vector2 at, float a)
{
    const ui_icon *icon = side == 'X' ? &MINI_X_ICON : &MINI_O_ICON;
    ui_icon_draw_flat(icon, (Vector2){at.x - UI_PX, at.y + UI_PX}, UI_PX, UI_INK, a);
    ui_icon_draw(icon, at, UI_PX, a);
}

static void draw_winner(const game_scene *g, const player_profile *you, const player_profile *foe,
                        float cx, float y, float max_w, float a)
{
    const player_profile *p = g->winner == g->you_side ? you : foe;
    const char *text = TextFormat("%s WINS", p->nick[0] ? p->nick : (g->winner == g->you_side ? "YOU" : "FOE"));
    const float icon = 9.0f * UI_PX, gap = 3.0f * UI_PX;
    float size = 30.0f, w;   /* body tier: capitals 9 pixels, like the icon */

    for (;;) {
        w = icon + gap + ui_measure_text(ui_font(), text, size, size / 10.0f).x;
        if (w <= max_w || size <= 16.0f)
            break;
        size = size > 40.0f ? size - 2.0f : (size >= 20.0f ? 15.0f : size - 2.0f);   /* then the smaller tiers */
    }
    {
        float x = ui_snap(cx - w / 2.0f);
        float tw = w - icon - gap;
        draw_mini_mark(g->winner, (Vector2){x, ui_snap(y + size / 2.0f - icon / 2.0f)}, a);
        ui_shadow_text(text, x + icon + gap + tw / 2.0f, y, size, WHITE, a);   /* the band is their color already */
    }
}

/* One line under the buttons once someone has said yes to a rematch
 * (both have to): who we're waiting on, or that the foe is in. */
static void draw_rematch_status(const game_scene *g, const player_profile *foe, float cx, float y, float a)
{
    int you_in = g->chose == GAME_REMATCH, foe_in = g->foe_rematch;
    const char *name = foe->nick[0] ? foe->nick : "YOUR FOE", *shown;
    char buf[32];
    Color c;

    if (!you_in && !foe_in)
        return;
    ui_fit_text(name, 150.0f, 12.0f, buf, (int)sizeof buf, &shown);
    if (you_in && foe_in) {
        ui_shadow_text("BOTH IN!", cx, y, 12.0f, UI_GOLD, a);
    } else if (you_in) {
        ui_shadow_text(TextFormat("WAITING FOR %s%s", shown, dots(g->time)), cx, y, 12.0f, UI_CREAM, a);
    } else {
        c = ColorLerp(UI_GOLD, WHITE, 0.5f + 0.5f * sinf(g->time * 8.0f));
        ui_shadow_text(TextFormat("%s WANTS A REMATCH!", shown), cx, y, 12.0f, c, a);
    }
}

static void draw_round_panel(const game_scene *g, const player_profile *you, const player_profile *foe)
{
    Font font = ui_font();
    float s = since_panel(g), a = clamp01(s / 0.2f);
    float slide = 24.0f * (1.0f - ease_out_cubic(s / 0.25f));
    Rectangle p = {PANEL.x, PANEL.y + slide, PANEL.width, PANEL.height};
    float cx = p.x + p.width / 2.0f;
    float left = TTT_REMATCH_MS / 1000.0f - s, k = clamp01(left / (TTT_REMATCH_MS / 1000.0f));

    if (s < 0.0f || g->hide_panel)
        return;
    /* Dim the board behind it. */
    DrawRectangleRec(backdrop_view(), fade((Color){8, 4, 18, 255}, 0.55f * a));
    {
        Color accent = g->winner ? pieces_side_color(g->winner) : (Color){150, 140, 190, 255};
        const char *verdict = !g->winner ? "DRAW" : g->winner == g->you_side ? "VICTORY" : "DEFEAT";
        Color plate = !g->winner ? (Color){118, 92, 182, 255} : g->winner == g->you_side ? UI_GOLD : UI_CORAL;
        ui_card(p, accent, 63.0f, g->time, a);
        /* VICTORY / DEFEAT / DRAW, from your side, on a tab over the top edge. */
        ui_tab((Rectangle){cx - 66.0f, p.y - 15.0f, 132.0f, 27.0f}, plate, verdict, 15.0f,
               g->winner == g->you_side ? UI_INK : WHITE, a);
    }

    /* The round: who took it, and how. */
    if (g->winner)
        draw_winner(g, you, foe, cx, p.y + 18.0f, p.width - 48.0f, a);
    else
        ui_shadow_text("NOBODY WINS", cx, p.y + 18.0f, 30.0f, WHITE, a);
    ui_shadow_text(reason_text(g), cx, p.y + 81.0f, 14.0f, (Color){200, 190, 230, 255}, a);

    /* The match so far, from your side; the tiles say what they count. */
    if (g->set_over)
        ui_shadow_text("FINAL SCORE", cx, p.y + 100.0f, 12.0f, UI_GOLD, a);
    draw_score_tile((Rectangle){cx - 183.0f, p.y + 120.0f, 111.0f, 75.0f}, g->wins, "WINS", UI_GOLD, g->gained == 0, s, a);
    draw_score_tile((Rectangle){cx - 54.0f, p.y + 120.0f, 108.0f, 75.0f}, g->losses, "LOSSES", UI_CORAL, g->gained == 1, s, a);
    draw_score_tile((Rectangle){cx + 72.0f, p.y + 120.0f, 111.0f, 75.0f}, g->draws, "DRAWS", UI_CREAM, g->gained == 2, s, a);

    if (!g->set_over) {
        Rectangle b = rematch_button();
        b.y += slide;
        if (g->chose == GAME_REMATCH) {
            ui_button(b, "ACCEPTED", font, 15.0f, NULL, (Color){58, 120, 84, 255}, (Color){30, 74, 50, 255}, a);
        } else {
            if (g->foe_rematch) {   /* they're in: the button calls for you */
                float pulse = 0.5f + 0.5f * sinf(g->time * 8.0f);
                Rectangle o = ui_snap_rect(b);
                DrawRectangleLinesEx((Rectangle){o.x - 2 * UI_PX, o.y - 2 * UI_PX, o.width + 4 * UI_PX, o.height + 4 * UI_PX},
                                     UI_PX, fade(UI_GOLD, a * (0.4f + 0.6f * pulse)));
            }
            ui_button(b, "REMATCH", font, 15.0f, NULL, (Color){92, 200, 124, 255}, (Color){36, 120, 70, 255}, a);
        }
    }
    {
        Rectangle b = leave_button(g);
        b.y += slide;
        ui_button(b, "FIND NEW FOE", font, 15.0f, NULL, (Color){118, 92, 182, 255},
                  (Color){64, 42, 108, 255}, a);
    }

    /* Time left to choose. */
    {
        Rectangle bar = ui_snap_rect((Rectangle){p.x + 24.0f, p.y + 294.0f, p.width - 48.0f, 6.0f});
        DrawRectangleRec((Rectangle){bar.x - UI_PX, bar.y + UI_PX, bar.width, bar.height}, fade(UI_INK, a));
        DrawRectangleRec(bar, fade((Color){30, 24, 50, 230}, a));
        DrawRectangleRec((Rectangle){bar.x, bar.y, ui_snap(bar.width * k), bar.height},
                         fade(left < 3.0f ? UI_CORAL : UI_GOLD, a));
    }
    if (!g->set_over)
        draw_rematch_status(g, foe, cx, p.y + 312.0f, a);
}

void game_draw(const game_scene *g, const player_profile *you, const player_profile *foe)
{
    char foe_side = other(g->you_side);

    backdrop_draw(g->time);
    draw_heartbeat(g);

    draw_round_banner(g);
    fx_layer_draw(&hud_layer);
    hud_pip_glow(g, YOU_HUD, 1, g->you_side, g->wins);
    hud_pip_glow(g, FOE_HUD, -1, foe_side, g->losses);
    hud_text(g, YOU_HUD, 1, "YOU", you, g->you_side);
    hud_text(g, FOE_HUD, -1, "FOE", foe, foe_side);
    draw_bar_shards(g, YOU_HUD, 1, g->you_side);
    draw_bar_shards(g, FOE_HUD, -1, foe_side);

    /* The match score between the HUDs: your wins - theirs. */
    ui_shadow_text("SCORE", SCREEN_W / 2.0f, YOU_HUD.y + 32.0f, 14.0f, (Color){200, 190, 230, 255}, 1.0f);
    ui_shadow_text(TextFormat("%d - %d", g->wins, g->losses), SCREEN_W / 2.0f, YOU_HUD.y + 50.0f,
                   30.0f, UI_CREAM, 1.0f);
    if (g->draws)
        ui_shadow_text(TextFormat(g->draws == 1 ? "%d DRAW" : "%d DRAWS", g->draws), SCREEN_W / 2.0f, YOU_HUD.y + 84.0f, 14.0f,
                       (Color){200, 190, 230, 255}, 1.0f);

    /* The board shakes with the strikes; once broken, its pieces are drawn instead. */
    {
        Vector2 s = strikes_shake();
        rlPushMatrix();
        rlTranslatef(s.x, s.y, 0.0f);
        if (!strikes_draw_board(board_pic.texture))
            draw_board(g);
        rlPopMatrix();
    }
    strikes_draw();

    draw_get_ready(g);

    /* Whose move it is. */
    if (!g->over && g->time >= GET_READY) {
        const char *who = g->both_sides            ? TextFormat("%c TO MOVE", g->turn)
                          : g->turn == g->you_side ? "YOUR MOVE"
                                                   : "FOE'S MOVE";
        ui_shadow_text(who, SCREEN_W / 2.0f, TURN_Y, 22.0f, pieces_side_color(g->turn), 1.0f);
    }
    if (g->both_sides)
        ui_shadow_text("LOCAL TEST MODE: YOU PLAY BOTH SIDES", SCREEN_W / 2.0f, HINT_Y - 2.0f, 14.0f,
                       (Color){200, 190, 230, 255}, 0.8f);

    if (g->over)
        draw_round_panel(g, you, foe);
}

void game_prerender(const game_scene *g)
{
    /* While the board is whole, keep a picture of it to break later. */
    if (strikes_board_live()) {
        int w = (int)(BOARD.width * BOARD_PIC_SCALE), h = (int)(BOARD.height * BOARD_PIC_SCALE);
        if (board_pic.id == 0) {
            board_pic = LoadRenderTexture(w, h);
            SetTextureFilter(board_pic.texture, TEXTURE_FILTER_BILINEAR);
        }
        BeginTextureMode(board_pic);
        ClearBackground(BLANK);
        /* Premultiplied, like the fx layers, so the see-through panel keeps its look. */
        rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA,
                                  RL_FUNC_ADD, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM_SEPARATE);
        rlPushMatrix();
        rlScalef(BOARD_PIC_SCALE, BOARD_PIC_SCALE, 1.0f);
        rlTranslatef(-BOARD.x, -BOARD.y, 0.0f);
        draw_board(g);
        rlPopMatrix();
        EndBlendMode();
        EndTextureMode();
    }
    strikes_prerender();

    /* The HUDs' pixel art. */
    fx_layer_begin(&hud_layer, HUD_BAND, HUD_PIX, 1);
    hud_art(g, YOU_HUD, 1, g->you_side, g->wins);
    hud_art(g, FOE_HUD, -1, other(g->you_side), g->losses);
    fx_layer_end(&hud_layer);
}

void game_unload(void)
{
    if (board_pic.id)
        UnloadRenderTexture(board_pic);
    board_pic.id = 0;
    fx_layer_unload(&hud_layer);
    strikes_unload();
}
