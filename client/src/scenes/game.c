#include "scenes/game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "raylib.h"

#include "board.h"
#include "gfx/backdrop.h"
#include "gfx/pieces.h"
#include "gfx/ui.h"
#include "protocol.h"

/* ---- Layout (640 x 720 canvas) ------------------------------------------------ */

#define HEADER_Y 14.0f
static const Rectangle YOU_CARD = {20, 46, 256, 160};
static const Rectangle FOE_CARD = {364, 46, 256, 160};
static const Rectangle BOARD = {150, 232, 340, 340};
#define TURN_Y 592.0f
#define HINT_Y 690.0f

static const Rectangle PANEL = {100, 222, 440, 330};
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

/* A side's time left right now, in seconds. Only the side to move runs. */
static float time_left(const game_scene *g, char side)
{
    float left = side == 'X' ? g->x_left : g->o_left;
    if (g->turn == side)
        left -= g->time - g->board_time;
    return left < 0.0f ? 0.0f : left;
}

/* Can the mouse play a move right now? */
static int can_move(const game_scene *g)
{
    return !g->over && (g->turn == 'X' || g->turn == 'O') &&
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
            if (cells[i] != '.' && g->cells[i] == '.')
                g->placed_at[i] = g->time;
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

static void draw_card(const game_scene *g, Rectangle r, const char *tag, const player_profile *p,
                      char side)
{
    int active = !g->over && g->turn == side;
    int flagged = g->over && strcmp(g->reason, "TIMEOUT") == 0 && g->winner == other(side);
    Color col = pieces_side_color(side);
    float left = time_left(g, side);
    Rectangle clock = {r.x + 16, r.y + 98, r.width - 32, 50};
    Color tcol = WHITE;

    ui_panel(r, 1.0f);
    DrawRectangleLinesEx(r, active ? 4.0f : 2.0f, fade(col, active ? 1.0f : 0.45f));

    ui_shadow_text(tag, r.x + r.width / 2.0f, r.y + 10.0f, 10.0f, (Color){200, 190, 230, 255},
                   1.0f);
    ui_shadow_text(p->nick[0] ? p->nick : "-", r.x + r.width / 2.0f, r.y + 26.0f, 22.0f, WHITE,
                   1.0f);
    ui_shadow_text(p->known ? TextFormat("RATING %d", p->rating) : "RATING -", r.x + r.width / 2.0f,
                   r.y + 54.0f, 12.0f, UI_GOLD, 1.0f);
    ui_shadow_text(p->known ? TextFormat("W %d   L %d   D %d", p->wins, p->losses, p->draws)
                            : "W -   L -   D -",
                   r.x + r.width / 2.0f, r.y + 74.0f, 12.0f, UI_CREAM, 1.0f);

    /* Which side they are this round, in the corner. */
    pieces_draw_mark(side, (Rectangle){r.x + r.width - 46, r.y + 6, 40, 40}, 1.0f, 1.0f);

    /* The clock: lit in the side's color while it runs. */
    DrawRectangleRec((Rectangle){clock.x - 3, clock.y + 3, clock.width, clock.height}, UI_INK);
    DrawRectangleRec(clock,
                     active ? fade(pieces_side_dark(side), 0.95f) : (Color){20, 14, 34, 255});
    DrawRectangleLinesEx(clock, 2.0f, active ? col : fade(WHITE, 0.15f));
    if (left < LOW_TIME && (active || flagged))
        tcol = fmodf(g->time, 0.5f) < 0.25f || flagged ? UI_CORAL : WHITE;
    else if (!active)
        tcol = (Color){170, 160, 200, 255};
    ui_shadow_text(TextFormat("%.2f", left), clock.x + clock.width / 2.0f, clock.y + 9.0f, 34.0f,
                   tcol, 1.0f);
}

static void draw_board(const game_scene *g)
{
    Vector2 mouse = GetMousePosition();
    int i;

    pieces_draw_board(BOARD, 1.0f);
    for (i = 0; i < 9; i++) {
        Rectangle c = cell_rect(i);
        if (g->cells[i] == 'X' || g->cells[i] == 'O') {
            float pop =
                g->placed_at[i] < 0.0f ? 1.0f : ease_out_cubic((g->time - g->placed_at[i]) / 0.12f);
            float scale = 1.25f - 0.25f * pop;
            float dim =
                g->has_line && i != g->line[0] && i != g->line[1] && i != g->line[2] ? 0.45f : 1.0f;
            pieces_draw_mark(g->cells[i], c, scale, (g->placed_at[i] < 0.0f ? 1.0f : pop) * dim);
        } else if (can_move(g) && CheckCollisionPointRec(mouse, c)) {
            /* Preview the move under the mouse. */
            pieces_draw_mark(g->turn, c, 0.9f, 0.3f);
        }
    }

    /* The winning line, drawn across once the round is over. */
    if (g->over && g->has_line) {
        Rectangle a = cell_rect(g->line[0]), b = cell_rect(g->line[2]);
        Vector2 p = {a.x + a.width / 2.0f, a.y + a.height / 2.0f};
        Vector2 q = {b.x + b.width / 2.0f, b.y + b.height / 2.0f};
        float k = ease_out_cubic((g->time - g->over_time) / 0.25f);
        Vector2 d = {(q.x - p.x) * 0.15f, (q.y - p.y) * 0.15f}; /* a little past each end */
        Vector2 s = {p.x - d.x, p.y - d.y};
        Vector2 e = {s.x + (q.x + d.x - s.x) * k, s.y + (q.y + d.y - s.y) * k};
        DrawLineEx((Vector2){s.x - 3, s.y + 3}, (Vector2){e.x - 3, e.y + 3}, 12.0f, UI_INK);
        DrawLineEx(s, e, 12.0f, UI_GOLD);
    }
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

static void draw_round_panel(const game_scene *g)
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
    ui_shadow_text(g->winner ? TextFormat("%c WINS", g->winner) : "DRAW", cx, p.y + 22.0f, 44.0f,
                   g->winner ? pieces_side_color(g->winner) : UI_CREAM, a);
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
    draw_card(g, YOU_CARD, "YOU", you, g->you_side);
    draw_card(g, FOE_CARD, "FOE", foe, foe_side);

    /* The match score between the cards: your wins - theirs. */
    ui_shadow_text(TextFormat("%d - %d", g->wins, g->losses), SCREEN_W / 2.0f, YOU_CARD.y + 52.0f,
                   24.0f, UI_CREAM, 1.0f);
    if (g->draws)
        ui_shadow_text(TextFormat(g->draws == 1 ? "%d DRAW" : "%d DRAWS", g->draws),
                       SCREEN_W / 2.0f, YOU_CARD.y + 84.0f, 10.0f, (Color){200, 190, 230, 255},
                       1.0f);

    draw_board(g);

    /* Whose move it is. */
    if (!g->over) {
        const char *who = g->both_sides            ? TextFormat("%c TO MOVE", g->turn)
                          : g->turn == g->you_side ? "YOUR MOVE"
                                                   : "FOE'S MOVE";
        ui_shadow_text(who, SCREEN_W / 2.0f, TURN_Y, 22.0f, pieces_side_color(g->turn), 1.0f);
    }
    if (g->both_sides)
        ui_shadow_text("LOCAL TEST MODE: YOU PLAY BOTH SIDES", SCREEN_W / 2.0f, HINT_Y, 10.0f,
                       (Color){200, 190, 230, 255}, 0.8f);

    if (g->over)
        draw_round_panel(g);
}
