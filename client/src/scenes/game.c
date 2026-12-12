#include "scenes/game.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#include "rlgl.h"

#include "board.h"
#include "gfx/backdrop.h"
#include "gfx/fx.h"
#include "gfx/pieces.h"
#include "gfx/strikes.h"
#include "gfx/ui.h"
#include "protocol.h"

/* ---- Layout (640 x 720 canvas) ------------------------------------------------ */

#define HEADER_Y 14.0f
static const Rectangle BOARD = {150, 140, 340, 340};
#define TURN_Y 494.0f
/* The two players' HUDs, fighting-game style in the bottom corners. */
static const Rectangle YOU_HUD = {10, 580, 236, 124};
static const Rectangle FOE_HUD = {394, 580, 236, 124};
#define HINT_Y 44.0f

static const Rectangle PANEL = {100, 145, 440, 330};

/* The first moment of a round: the board's up, nobody's clock runs yet. */
#define GET_READY (TTT_GET_READY_MS / 1000.0f)
#define LOW_TIME 2.0f /* the clock turns red under this many seconds */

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
static const Rectangle HUD_BAND = {0, 573, 640, 144}; /* the canvas strip the HUD layer covers */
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

/* The panel's buttons: REMATCH and LEAVE MATCH side by side, or LEAVE MATCH
 * alone once the match is over. */
static Rectangle rematch_button(void)
{
    return (Rectangle){PANEL.x + 24, PANEL.y + 206, 186, 54};
}
static Rectangle leave_button(const game_scene *g)
{
    if (g->set_over)
        return (Rectangle){PANEL.x + (PANEL.width - 220) / 2.0f, PANEL.y + 206, 220, 54};
    return (Rectangle){PANEL.x + PANEL.width - 24 - 186, PANEL.y + 206, 186, 54};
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

game_action game_update(game_scene *g, float dt, int *cell)
{
    Vector2 mouse = GetMousePosition();
    int hand = 0, i;
    game_action act = GAME_NONE;

    g->time += dt;
    strikes_update(dt);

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
            if (ui_clicked(rematch_button())) {
                g->chose = GAME_REMATCH;
                act = GAME_REMATCH;
            }
        }
        hand |= CheckCollisionPointRec(mouse, leave_button(g));
        if (act == GAME_NONE && ui_clicked(leave_button(g))) {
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
#define HH 41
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

/* One HUD's art: the slab, the side badge, the name plate and the clock bar. */
static void hud_art(const game_scene *g, Rectangle r, int dir, char side)
{
    hud_geo h = hud_at(r, dir);
    int active = !g->over && g->turn == side && g->time >= GET_READY;
    int flagged = g->over && strcmp(g->reason, "TIMEOUT") == 0 && g->winner == other(side);
    float left = time_left(g, side), frac = left / (TTT_CLOCK_MS / 1000.0f);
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

    /* The clock bar: ten segments that empty toward the outer edge. */
    {
        int bx = hx(h, 3, HW - 12), bw = HW - 12, by = h.y + 33, bh = 5;
        int segs = 10, inner = bw - 2;
        Color fill = blink ? UI_CORAL : (active || low ? col : fx_alpha(col, 0.55f));
        Color fill_lit = blink ? fx_mix(UI_CORAL, WHITE, 0.5f) : (active ? light : fx_alpha(light, 0.5f));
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
            int ax = hx(h, HW - 18 + k * 4, 3), ay = h.y + 23;
            Color c = lit ? light : fx_alpha(col, 0.6f);
            for (j = 0; j < 5; j++) {
                int d = 2 - abs(j - 2);
                px_rect(dir > 0 ? ax + d : ax + 2 - d, ay + j, 1, 1, c);
            }
        }
    }
}

/* One HUD's text, over its art. */
static void hud_text(const game_scene *g, Rectangle r, int dir, const char *tag,
                     const player_profile *p, char side)
{
    hud_geo h = hud_at(r, dir);
    int active = !g->over && g->turn == side && g->time >= GET_READY;
    int flagged = g->over && strcmp(g->reason, "TIMEOUT") == 0 && g->winner == other(side);
    float left = time_left(g, side);
    int low = left < LOW_TIME && (active || flagged);
    int blink = low && (fmodf(g->time, 0.5f) < 0.25f || flagged);
    Color tcol = blink ? UI_CORAL : (active ? WHITE : (Color){170, 160, 200, 255});
    const char *nick = p->nick[0] ? p->nick : "-";
    float px0 = (float)hx(h, 23, HW - 26), pcx = cvx(px0 + (float)(HW - 26 - 3) / 2.0f);
    float size = 20.0f;

    while (size > 10.0f && MeasureTextEx(GetFontDefault(), nick, size, size / 10.0f).x > (HW - 34) * HUD_PIX)
        size -= 10.0f; /* whole steps of the font's own pixels */
    /* YOU / FOE stamped into the colored band, in ink. */
    DrawText(tag, (int)(pcx - (float)MeasureText(tag, 10) / 2.0f), (int)cvy((float)h.y) + 2, 10, UI_INK);
    ui_shadow_text(nick, pcx, cvy((float)h.y + 6.0f) + (9.0f * HUD_PIX - size) / 2.0f + 1.0f, size, WHITE, 1.0f);
    ui_shadow_text(p->known ? TextFormat("RTG %d  %dW %dL %dD", p->rating, p->wins, p->losses, p->draws) : "RTG -",
                   pcx, cvy((float)h.y + 16.0f) + 2.0f, 10.0f, UI_GOLD, 1.0f);
    ui_shadow_text(TextFormat("%.2f", left), cvx((float)hx(h, 3, HW - 12) + (HW - 12) / 2.0f), cvy((float)h.y + 21.0f),
                   30.0f, tcol, 1.0f);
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
            pieces_draw_mark(g->turn, c, 0.9f, 0.3f);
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

static void draw_score_column(float cx, float y, int n, const char *label, Color c, float a)
{
    ui_shadow_text(TextFormat("%d", n), cx, y, 30.0f, c, a);
    ui_shadow_text(label, cx, y + 38.0f, 10.0f, (Color){200, 190, 230, 255}, a);
}

/* "<name> WINS" with their mark beside it, shrunk to fit the panel. */
static void draw_winner(const game_scene *g, const player_profile *you, const player_profile *foe,
                        float cx, float y, float max_w, float a)
{
    const player_profile *p = g->winner == g->you_side ? you : foe;
    const char *text = TextFormat("%s WINS", p->nick[0] ? p->nick : (g->winner == g->you_side ? "YOU" : "FOE"));
    float size = 40.0f, icon, gap, w;

    for (;;) {
        icon = size * 1.15f;
        gap = size * 0.3f;
        w = icon + gap + MeasureTextEx(GetFontDefault(), text, size, size / 10.0f).x;
        if (w <= max_w || size <= 16.0f)
            break;
        size -= 2.0f;
    }
    {
        float x = cx - w / 2.0f;
        float tw = w - icon - gap;
        pieces_draw_mark(g->winner, (Rectangle){x, y + size / 2.0f - icon / 2.0f, icon, icon}, 1.25f, a);
        ui_shadow_text(text, x + icon + gap + tw / 2.0f, y, size, pieces_side_color(g->winner), a);
    }
}

static void draw_round_panel(const game_scene *g, const player_profile *you, const player_profile *foe)
{
    Font font = GetFontDefault();
    float s = since_panel(g), a = clamp01(s / 0.2f);
    float slide = 24.0f * (1.0f - ease_out_cubic(s / 0.25f));
    Rectangle p = {PANEL.x, PANEL.y + slide, PANEL.width, PANEL.height};
    float cx = p.x + p.width / 2.0f;
    float left = TTT_REMATCH_MS / 1000.0f - s, k = clamp01(left / (TTT_REMATCH_MS / 1000.0f));

    if (s < 0.0f)
        return;
    /* Dim the board behind it. */
    DrawRectangleRec(backdrop_view(), fade((Color){8, 4, 18, 255}, 0.55f * a));
    ui_panel(p, a);
    if (g->winner)
        DrawRectangleLinesEx(p, 3.0f, fade(pieces_side_color(g->winner), a));

    /* The round: who took it, and how. */
    if (g->winner)
        draw_winner(g, you, foe, cx, p.y + 24.0f, p.width - 48.0f, a);
    else
        ui_shadow_text("DRAW", cx, p.y + 22.0f, 44.0f, UI_CREAM, a);
    ui_shadow_text(reason_text(g), cx, p.y + 76.0f, 12.0f, UI_CREAM, a);

    /* This match so far, from your side. */
    ui_shadow_text(g->set_over ? "FINAL SCORE" : "THIS MATCH", cx, p.y + 108.0f, 10.0f,
                   (Color){200, 190, 230, 255}, a);
    draw_score_column(cx - 110.0f, p.y + 128.0f, g->wins, "WINS", UI_GOLD, a);
    draw_score_column(cx, p.y + 128.0f, g->losses, "LOSSES", UI_CORAL, a);
    draw_score_column(cx + 110.0f, p.y + 128.0f, g->draws, "DRAWS", UI_CREAM, a);

    if (!g->set_over) {
        Rectangle b = rematch_button();
        b.y += slide;
        if (g->chose == GAME_REMATCH)
            ui_button(b, TextFormat("WAITING%s", dots(g->time)), font, 18.0f, NULL,
                      (Color){58, 120, 84, 255}, (Color){30, 74, 50, 255}, a);
        else
            ui_button(b, "REMATCH", font, 22.0f, NULL, (Color){92, 200, 124, 255},
                      (Color){36, 120, 70, 255}, a);
    }
    {
        Rectangle b = leave_button(g);
        b.y += slide;
        ui_button(b, "LEAVE MATCH", font, 20.0f, NULL, (Color){118, 92, 182, 255},
                  (Color){64, 42, 108, 255}, a);
    }

    /* Time left to choose. */
    {
        Rectangle bar = {cx - 100.0f, p.y + 286.0f, 200.0f, 8.0f};
        DrawRectangleRec((Rectangle){bar.x - 3, bar.y + 3, bar.width, bar.height}, fade(UI_INK, a));
        DrawRectangleRec(bar, fade((Color){30, 24, 50, 230}, a));
        DrawRectangleRec((Rectangle){bar.x, bar.y, floorf(bar.width * k), bar.height},
                         fade(left < 3.0f ? UI_CORAL : UI_GOLD, a));
        DrawRectangleLinesEx(bar, 1.0f, fade(UI_INK, a));
    }
    if (!g->set_over && !g->both_sides && (g->foe_rematch || g->chose == GAME_REMATCH))
        ui_shadow_text(g->foe_rematch ? "YOUR FOE WANTS A REMATCH"
                                      : TextFormat("WAITING FOR YOUR FOE%s", dots(g->time)),
                       cx, p.y + 304.0f, 10.0f, UI_CREAM, a);
}

void game_draw(const game_scene *g, const player_profile *you, const player_profile *foe)
{
    char foe_side = other(g->you_side);

    backdrop_draw(g->time);

    ui_shadow_text(TextFormat("ROUND %d", g->round), SCREEN_W / 2.0f, HEADER_Y, 20.0f, UI_GOLD,
                   1.0f);
    fx_layer_draw(&hud_layer);
    hud_text(g, YOU_HUD, 1, "YOU", you, g->you_side);
    hud_text(g, FOE_HUD, -1, "FOE", foe, foe_side);

    /* The match score between the HUDs: your wins - theirs. */
    ui_shadow_text("SCORE", SCREEN_W / 2.0f, YOU_HUD.y + 34.0f, 10.0f, (Color){200, 190, 230, 255}, 1.0f);
    ui_shadow_text(TextFormat("%d - %d", g->wins, g->losses), SCREEN_W / 2.0f, YOU_HUD.y + 50.0f,
                   30.0f, UI_CREAM, 1.0f);
    if (g->draws)
        ui_shadow_text(TextFormat(g->draws == 1 ? "%d DRAW" : "%d DRAWS", g->draws), SCREEN_W / 2.0f, YOU_HUD.y + 86.0f, 10.0f,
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
        ui_shadow_text("LOCAL TEST MODE: YOU PLAY BOTH SIDES", SCREEN_W / 2.0f, HINT_Y, 10.0f,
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
    hud_art(g, YOU_HUD, 1, g->you_side);
    hud_art(g, FOE_HUD, -1, other(g->you_side));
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
