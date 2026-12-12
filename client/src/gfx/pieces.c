#include "gfx/pieces.h"

#include <math.h>

#include "gfx/ui.h"

#define BOARD_FILE "assets/sprites/board.png"
#define MARK_X_FILE "assets/sprites/mark_x.png"
#define MARK_O_FILE "assets/sprites/mark_o.png"

#define MARK_MARGIN 0.16f /* empty space around a mark, as a share of its cell */

static Texture2D board_tex, x_tex, o_tex; /* id 0 = no file: draw the placeholder */

static Color fade(Color c, float a)
{
    a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    c.a = (unsigned char)((float)c.a * a);
    return c;
}

static Texture2D load_optional(const char *path)
{
    Texture2D t = {0};
    if (FileExists(path)) {
        t = LoadTexture(path);
        GenTextureMipmaps(&t); /* art drawn at 2x stays smooth scaled down */
        SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    }
    return t;
}

void pieces_load(void)
{
    board_tex = load_optional(BOARD_FILE);
    x_tex = load_optional(MARK_X_FILE);
    o_tex = load_optional(MARK_O_FILE);
}

void pieces_unload(void)
{
    if (board_tex.id)
        UnloadTexture(board_tex);
    if (x_tex.id)
        UnloadTexture(x_tex);
    if (o_tex.id)
        UnloadTexture(o_tex);
}

Color pieces_side_color(char side)
{
    return side == 'X' ? (Color){255, 104, 112, 255} : (Color){132, 118, 255, 255};
}

Color pieces_side_dark(char side)
{
    return side == 'X' ? (Color){116, 14, 48, 255} : (Color){38, 24, 116, 255};
}

static void draw_texture_in(Texture2D t, Rectangle r, float alpha)
{
    DrawTexturePro(t, (Rectangle){0, 0, (float)t.width, (float)t.height}, r, (Vector2){0, 0}, 0.0f,
                   fade(WHITE, alpha));
}

void pieces_draw_board(Rectangle r, float alpha)
{
    float cw = r.width / 3.0f, ch = r.height / 3.0f, w = 6.0f;
    int i;

    if (board_tex.id) {
        draw_texture_in(board_tex, r, alpha);
        return;
    }
    /* Placeholder: a dark panel with four cream grid bars, ink shadows down-left. */
    ui_panel(r, alpha);
    for (i = 1; i < 3; i++) {
        float x = floorf(r.x + cw * (float)i - w / 2.0f),
              y = floorf(r.y + ch * (float)i - w / 2.0f);
        DrawRectangleRec((Rectangle){x - 3, r.y + 14 + 3, w, r.height - 28}, fade(UI_INK, alpha));
        DrawRectangleRec((Rectangle){r.x + 14 - 3, y + 3, r.width - 28, w}, fade(UI_INK, alpha));
    }
    for (i = 1; i < 3; i++) {
        float x = floorf(r.x + cw * (float)i - w / 2.0f),
              y = floorf(r.y + ch * (float)i - w / 2.0f);
        DrawRectangleRec((Rectangle){x, r.y + 14, w, r.height - 28}, fade(UI_CREAM, alpha * 0.85f));
        DrawRectangleRec((Rectangle){r.x + 14, y, r.width - 28, w}, fade(UI_CREAM, alpha * 0.85f));
    }
}

/* ---- Placeholder marks ----------------------------------------------------------
 * Drawn like a small, calm version of the intro: the X is two blade cuts
 * (tapered strokes with a hot core), the O a ring the hammer stamped in
 * (lit rim, shaded inside, a dent and a few cracks round it). */

static const Color X_DEEP = {60, 4, 18, 255};
static const Color X_HOT = {255, 150, 130, 255};
static const Color O_DEEP = {20, 12, 60, 255};
static const Color O_LIGHT = {200, 192, 255, 255};
static const Color O_SHADE = {60, 44, 170, 255};

/* A triangle in the winding raylib draws (it culls the other one). */
static void tri(Vector2 a, Vector2 b, Vector2 c, Color col)
{
    float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (cross > 0.0f)
        DrawTriangle(a, c, b, col);
    else
        DrawTriangle(a, b, c, col);
}

/* One cut from a to b, bowed sideways by bow: widest (half-width thick)
 * in the middle, sharp at both ends. off moves the whole stroke. */
static void blade(Vector2 a, Vector2 b, float bow, float thick, Vector2 off, Color col)
{
    enum { N = 16 };
    float dx = b.x - a.x, dy = b.y - a.y, len = sqrtf(dx * dx + dy * dy);
    Vector2 ctrl = {(a.x + b.x) / 2.0f - dy / len * bow + off.x, (a.y + b.y) / 2.0f + dx / len * bow + off.y};
    Vector2 l[N + 1], r[N + 1];
    int i;

    a.x += off.x; a.y += off.y;
    b.x += off.x; b.y += off.y;
    for (i = 0; i <= N; i++) {
        float u = (float)i / N, v = 1.0f - u;
        Vector2 p = {v * v * a.x + 2 * v * u * ctrl.x + u * u * b.x, v * v * a.y + 2 * v * u * ctrl.y + u * u * b.y};
        Vector2 tg = {2 * v * (ctrl.x - a.x) + 2 * u * (b.x - ctrl.x), 2 * v * (ctrl.y - a.y) + 2 * u * (b.y - ctrl.y)};
        float tl = fmaxf(0.0001f, sqrtf(tg.x * tg.x + tg.y * tg.y));
        float w = thick * powf(sinf(PI * u), 0.7f) + 0.4f;
        l[i] = (Vector2){p.x - tg.y / tl * w, p.y + tg.x / tl * w};
        r[i] = (Vector2){p.x + tg.y / tl * w, p.y - tg.x / tl * w};
    }
    for (i = 0; i < N; i++) {
        tri(l[i], r[i], r[i + 1], col);
        tri(l[i], r[i + 1], l[i + 1], col);
    }
}

static void draw_x(Rectangle box, float size, float alpha)
{
    Vector2 a1 = {box.x, box.y}, b1 = {box.x + size, box.y + size};
    Vector2 a2 = {box.x + size, box.y}, b2 = {box.x, box.y + size};
    float bow = size * 0.07f, thick = size * 0.11f, rim = fmaxf(1.5f, size * 0.025f);
    float sh = fmaxf(2.0f, size * 0.05f);
    Vector2 none = {0, 0}, down = {-sh, sh};
    Color body = pieces_side_color('X');

    /* Each pass for both cuts before the next, so the crossing merges. */
    blade(a1, b1, bow, thick + rim, down, fade(UI_INK, alpha));
    blade(a2, b2, -bow, thick + rim, down, fade(UI_INK, alpha));
    blade(a1, b1, bow, thick + rim, none, fade(X_DEEP, alpha));
    blade(a2, b2, -bow, thick + rim, none, fade(X_DEEP, alpha));
    blade(a1, b1, bow, thick, none, fade(body, alpha));
    blade(a2, b2, -bow, thick, none, fade(body, alpha));
    blade(a1, b1, bow, thick * 0.35f, none, fade(X_HOT, alpha));
    blade(a2, b2, -bow, thick * 0.35f, none, fade(X_HOT, alpha));
}

static void draw_o(Vector2 c, float size, float alpha)
{
    static const float CRACKS[4] = {32.0f, 148.0f, 218.0f, 318.0f};   /* degrees, fixed so it never jitters */
    float ro = size / 2.0f, thick = size * 0.2f, ri = ro - thick;
    float rim = fmaxf(1.5f, size * 0.025f), sh = fmaxf(2.0f, size * 0.05f);
    Color body = pieces_side_color('O');
    int i;

    if (size >= 40.0f) {
        /* The dent it was pressed into, and cracks off its edge. */
        DrawRing(c, ro, ro + size * 0.07f, 0.0f, 360.0f, 48, fade(UI_INK, 0.35f * alpha));
        for (i = 0; i < 4; i++) {
            float an = CRACKS[i] * DEG2RAD, len = size * (0.09f + 0.03f * (float)(i % 2));
            Vector2 p0 = {c.x + cosf(an) * (ro - 1.0f), c.y + sinf(an) * (ro - 1.0f)};
            Vector2 pm = {c.x + cosf(an + 0.08f) * (ro + len * 0.5f), c.y + sinf(an + 0.08f) * (ro + len * 0.5f)};
            Vector2 p1 = {c.x + cosf(an - 0.02f) * (ro + len), c.y + sinf(an - 0.02f) * (ro + len)};
            DrawLineEx(p0, pm, fmaxf(1.5f, size * 0.03f), fade(O_DEEP, alpha));
            DrawLineEx(pm, p1, fmaxf(1.0f, size * 0.018f), fade(O_DEEP, alpha));
        }
    }
    DrawRing((Vector2){c.x - sh, c.y + sh}, ri - rim, ro + rim, 0.0f, 360.0f, 64, fade(UI_INK, alpha));
    DrawRing(c, ri - rim, ro + rim, 0.0f, 360.0f, 64, fade(O_DEEP, alpha));
    DrawRing(c, ri, ro, 0.0f, 360.0f, 64, fade(body, alpha));
    DrawRing(c, ro - thick * 0.34f, ro - thick * 0.1f, 200.0f, 340.0f, 40, fade(O_LIGHT, alpha));   /* light on the top rim */
    DrawRing(c, ri + thick * 0.08f, ri + thick * 0.3f, 20.0f, 160.0f, 40, fade(O_SHADE, alpha));   /* shade inside the bottom */
}

void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha)
{
    float size = fminf(cell.width, cell.height) * (1.0f - 2.0f * MARK_MARGIN) * scale;
    Vector2 c = {cell.x + cell.width / 2.0f, cell.y + cell.height / 2.0f};
    Rectangle box = {c.x - size / 2.0f, c.y - size / 2.0f, size, size};
    Texture2D tex = mark == 'X' ? x_tex : o_tex;

    if (mark != 'X' && mark != 'O')
        return;
    if (tex.id) {
        draw_texture_in(tex, box, alpha);
        return;
    }
    if (mark == 'X')
        draw_x(box, size, alpha);
    else
        draw_o(c, size, alpha);
}
