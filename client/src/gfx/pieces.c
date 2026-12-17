#include "gfx/pieces.h"

#include "gfx/fx.h"
#include "gfx/ui.h"

static Texture2D board, mark_x, mark_o;

static Texture2D load_sprite(const char *file)
{
    Texture2D t = LoadTexture(file);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);   /* hard pixels */
    return t;
}

void pieces_load(void)
{
    board = load_sprite("assets/sprites/board.png");
    mark_x = load_sprite("assets/sprites/mark_x.png");
    mark_o = load_sprite("assets/sprites/mark_o.png");
}

void pieces_unload(void)
{
    UnloadTexture(board);
    UnloadTexture(mark_x);
    UnloadTexture(mark_o);
    board = mark_x = mark_o = (Texture2D){0};
}

Color pieces_side_color(char side)
{
    return side == 'X' ? (Color){255, 104, 112, 255} : (Color){132, 118, 255, 255};
}

Color pieces_side_dark(char side)
{
    return side == 'X' ? (Color){116, 14, 48, 255} : (Color){38, 24, 116, 255};
}

void pieces_draw_board(Rectangle r, float alpha)
{
    r = ui_snap_rect(r);
    DrawRectangleRec((Rectangle){r.x - 2 * UI_PX, r.y + 2 * UI_PX, r.width, r.height}, fx_fade(UI_INK, alpha * 0.85f));
    DrawTexturePro(board, (Rectangle){0, 0, (float)board.width, (float)board.height}, r, (Vector2){0, 0}, 0.0f,
                   fx_fade(WHITE, alpha));
}

void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha)
{
    Texture2D tex = mark == 'X' ? mark_x : mark_o;
    /* One texel per game pixel at scale 1, centered on the cell (on the grid). */
    float w = (float)tex.width * UI_PX * scale, h = (float)tex.height * UI_PX * scale;
    Vector2 c = {cell.x + cell.width / 2.0f, cell.y + cell.height / 2.0f};
    Rectangle box = {ui_snap(c.x - w / 2.0f), ui_snap(c.y - h / 2.0f), w, h};
    Rectangle src = {0, 0, (float)tex.width, (float)tex.height};

    if (mark != 'X' && mark != 'O')
        return;
    /* A shadow of the sprite itself, a game pixel down and left, then the sprite. */
    DrawTexturePro(tex, src, (Rectangle){box.x - UI_PX, box.y + UI_PX, w, h}, (Vector2){0, 0}, 0.0f,
                   fx_fade((Color){20, 12, 30, 255}, alpha * 0.85f));
    DrawTexturePro(tex, src, box, (Vector2){0, 0}, 0.0f, fx_fade(WHITE, alpha));
}
