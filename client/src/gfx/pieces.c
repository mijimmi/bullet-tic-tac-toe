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

void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha)
{
    float size = fminf(cell.width, cell.height) * (1.0f - 2.0f * MARK_MARGIN) * scale;
    Vector2 c = {cell.x + cell.width / 2.0f, cell.y + cell.height / 2.0f};
    Rectangle box = {c.x - size / 2.0f, c.y - size / 2.0f, size, size};
    Texture2D tex = mark == 'X' ? x_tex : o_tex;
    Color col = pieces_side_color(mark);
    float thick = fmaxf(3.0f, size * 0.16f), sh = fmaxf(2.0f, size * 0.05f);

    if (mark != 'X' && mark != 'O')
        return;
    if (tex.id) {
        draw_texture_in(tex, box, alpha);
        return;
    }
    /* Placeholder: a thick X or ring in the side's color, with a hard ink shadow. */
    if (mark == 'X') {
        Vector2 a = {box.x, box.y}, b = {box.x + size, box.y + size};
        Vector2 d = {box.x + size, box.y}, e = {box.x, box.y + size};
        DrawLineEx((Vector2){a.x - sh, a.y + sh}, (Vector2){b.x - sh, b.y + sh}, thick,
                   fade(UI_INK, alpha));
        DrawLineEx((Vector2){d.x - sh, d.y + sh}, (Vector2){e.x - sh, e.y + sh}, thick,
                   fade(UI_INK, alpha));
        DrawLineEx(a, b, thick, fade(col, alpha));
        DrawLineEx(d, e, thick, fade(col, alpha));
    } else {
        float ro = size / 2.0f, ri = ro - thick;
        DrawRing((Vector2){c.x - sh, c.y + sh}, ri, ro, 0.0f, 360.0f, 48, fade(UI_INK, alpha));
        DrawRing(c, ri, ro, 0.0f, 360.0f, 48, fade(col, alpha));
    }
}
