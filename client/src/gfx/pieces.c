#include "gfx/pieces.h"

#include <math.h>
#include <stdlib.h>

#include "gfx/ui.h"

#define BOARD_FILE "assets/sprites/board.png"
#define MARK_X_FILE "assets/sprites/mark_x.png"
#define MARK_O_FILE "assets/sprites/mark_o.png"

/* The board and marks, one texel per game pixel. Loaded from the PNGs if
 * they're there, otherwise built in code (pieces_export writes those). */
static Texture2D board_px, x_px, o_px;
static Image build_board_image(void);
static void build_mark_images(Image *x, Image *o);

static Color fade(Color c, float a)
{
    a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    c.a = (unsigned char)((float)c.a * a);
    return c;
}

static Texture2D sprite_from(Image img)
{
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);   /* hard pixels */
    UnloadImage(img);
    return t;
}

void pieces_load(void)
{
    Image xi, oi;
    build_mark_images(&xi, &oi);
    if (FileExists(MARK_X_FILE)) {
        UnloadImage(xi);
        xi = LoadImage(MARK_X_FILE);
    }
    if (FileExists(MARK_O_FILE)) {
        UnloadImage(oi);
        oi = LoadImage(MARK_O_FILE);
    }
    board_px = sprite_from(FileExists(BOARD_FILE) ? LoadImage(BOARD_FILE) : build_board_image());
    x_px = sprite_from(xi);
    o_px = sprite_from(oi);
}

void pieces_unload(void)
{
    if (board_px.id)
        UnloadTexture(board_px);
    if (x_px.id)
        UnloadTexture(x_px);
    if (o_px.id)
        UnloadTexture(o_px);
    board_px.id = x_px.id = o_px.id = 0;
}

int pieces_export(const char *dir)
{
    Image b = build_board_image(), x, o;
    int ok;
    build_mark_images(&x, &o);
    ok = ExportImage(b, TextFormat("%s/board.png", dir)) && ExportImage(x, TextFormat("%s/mark_x.png", dir)) &&
         ExportImage(o, TextFormat("%s/mark_o.png", dir));
    UnloadImage(b);
    UnloadImage(x);
    UnloadImage(o);
    return ok;
}

Color pieces_side_color(char side)
{
    return side == 'X' ? (Color){255, 104, 112, 255} : (Color){132, 118, 255, 255};
}

Color pieces_side_dark(char side)
{
    return side == 'X' ? (Color){116, 14, 48, 255} : (Color){38, 24, 116, 255};
}


/* ---- Placeholder board: a pixel-art tatami ---------------------------------------
 * Nine square tatami (the Ryukyu kind, weave turned on alternate squares)
 * in a lacquered wooden frame with gold corner fittings. The dark cloth
 * edging (heri) between the mats is the grid. Built once into a small
 * texture and drawn with hard pixels, about 3 canvas pixels each. */

#define BOARD_PX 114            /* texture size; 38 per cell, so the edging sits on the cell lines */
#define FRAME_PX 5

static const Color B_INK = {20, 12, 24, 255};
static const Color WOOD_HI = {116, 60, 70, 255}, WOOD = {76, 34, 46, 255}, WOOD_DK = {54, 22, 34, 255};
static const Color WOOD_SH = {36, 15, 25, 255};
static const Color B_GOLD = {226, 170, 70, 255}, B_GOLD_HI = {255, 230, 150, 255}, B_GOLD_SH = {146, 92, 32, 255};
static const Color STRAW_HI = {98, 96, 66, 255}, STRAW = {78, 77, 52, 255}, STRAW_DK = {54, 53, 36, 255};
static const Color HERI_HI = {74, 54, 104, 255}, HERI = {42, 27, 64, 255}, HERI_DK = {24, 14, 40, 255};
static const Color HERI_GOLD = {156, 120, 62, 255};

static unsigned hash2(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static Color shade(Color c, int d)
{
    int v[3] = {c.r + d, c.g + d, c.b + d}, i;
    for (i = 0; i < 3; i++)
        v[i] = v[i] < 0 ? 0 : (v[i] > 255 ? 255 : v[i]);
    return (Color){(unsigned char)v[0], (unsigned char)v[1], (unsigned char)v[2], c.a};
}

static int min4(int a, int b, int c, int d)
{
    int m = a < b ? a : b;
    m = m < c ? m : c;
    return m < d ? m : d;
}

/* The straw of one mat at (x, y). */
static Color straw_at(int x, int y)
{
    const int C = BOARD_PX / 3;
    int cx = x / C > 2 ? 2 : x / C, cy = y / C > 2 ? 2 : y / C;
    int across = (cx + cy) % 2 == 0;            /* which way this mat's weave runs */
    int u = across ? x : y, v = across ? y : x; /* u along the reeds, v across them */
    int lx = x - cx * C, ly = y - cy * C;
    int edge = min4(lx, ly, C - 1 - lx, C - 1 - ly);
    unsigned n = hash2(x, y) & 31;
    Color c = v % 2 == 0 ? STRAW_HI : STRAW;    /* a lit reed, then its shadow */

    if ((v / 2) % 2)
        c = shade(c, -7);
    if (u % 7 == (v / 2 % 2 ? 3 : 0) && v % 2 == 1)
        c = STRAW_DK;                            /* the binding threads, staggered */
    if (n == 0)
        c = shade(c, 10);
    else if (n == 1)
        c = shade(c, -10);
    if (edge < 4)
        c = shade(c, -(4 - edge) * 5);           /* each mat sinks a little at its edges */
    return shade(c, 8 - (x + y) * 18 / (2 * BOARD_PX)); /* moonlight from the top left */
}

static Image build_board_image(void)
{
    const int N = BOARD_PX, F = FRAME_PX, C = BOARD_PX / 3;
    Image img = GenImageColor(N, N, BLANK);
    int x, y, k;

    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            int d = min4(x, y, N - 1 - x, N - 1 - y);
            Color c;
            if (d >= F) {
                /* The mats, with the edging: a band inside the frame, and the grid. */
                int t = -1;
                for (k = 1; k < 3; k++) {
                    if (abs(x - k * C) <= 1)
                        t = x - k * C + 1;
                    if (abs(y - k * C) <= 1)
                        t = t >= 0 ? (t < y - k * C + 1 ? t : y - k * C + 1) : y - k * C + 1;
                }
                if (d < F + 2)
                    t = d - F == 0 ? 2 : 1;
                if (t >= 0) {
                    int along = abs(x - C) <= 1 || abs(x - 2 * C) <= 1 ? y : x;
                    c = t == 0 ? HERI_HI : (t == 1 ? HERI : HERI_DK);
                    if (t == 1 && along % 4 == 1 && d >= F + 2)
                        c = HERI_GOLD;               /* the edging's woven pattern */
                } else {
                    c = straw_at(x, y);
                }
            } else {
                /* The frame: lacquered wood, lit on the top and left. */
                int lit = d == y || d == x;
                int len = (d == y || d == N - 1 - y) ? x : y;
                if (d == 0)
                    c = B_INK;
                else if (d == 1)
                    c = lit ? WOOD_HI : WOOD_SH;
                else if (d == F - 1)
                    c = B_INK;
                else
                    c = (hash2(len / 6 + d * 31, d) & 3) == 0 ? WOOD_DK : WOOD;
                /* Gold fittings over each corner. */
                {
                    int mx = x < N - 1 - x ? x : N - 1 - x, my = y < N - 1 - y ? y : N - 1 - y;
                    if (d > 0 && ((mx < 11 && my < F) || (my < 11 && mx < F))) {
                        c = d == 1 ? (lit ? B_GOLD_HI : B_GOLD_SH) : (d == F - 1 ? B_GOLD_SH : B_GOLD);
                        if (mx == 2 && my == 2)
                            c = B_GOLD_HI;             /* the rivet */
                        if ((mx == 10 && my < F) || (my == 10 && mx < F))
                            c = B_GOLD_SH;
                    }
                }
            }
            ImageDrawPixel(&img, x, y, c);
        }
    return img;
}

void pieces_draw_board(Rectangle r, float alpha)
{
    r = ui_snap_rect(r);
    DrawRectangleRec((Rectangle){r.x - 2 * UI_PX, r.y + 2 * UI_PX, r.width, r.height}, fade(UI_INK, alpha * 0.85f));
    DrawTexturePro(board_px, (Rectangle){0, 0, (float)board_px.width, (float)board_px.height}, r, (Vector2){0, 0}, 0.0f,
                   fade(WHITE, alpha));
}

/* ---- Placeholder marks: pixel art ----------------------------------------------
 * Each mark is a small sprite built once and drawn with hard pixels (about
 * 3 canvas pixels each, like the board): the X two curved blade strokes,
 * tapered, dark-edged, with a hot core; the O a stamped ring, lit along
 * its top, shaded inside along the bottom, with a glint. */

#define MARK_PX 26   /* sprite size */

static const Color X_DEEP = {60, 4, 18, 255}, X_SHADE = {150, 20, 44, 255}, X_HOT = {255, 150, 130, 255};
static const Color O_DEEP = {20, 12, 60, 255}, O_SHADE = {60, 44, 170, 255}, O_LIGHT = {200, 192, 255, 255};

/* Pixel (x, y) against one blade stroke from a to b, bowed by bow:
 * 0 outside, 1 outline, 2 shade, 3 body, 4 hot core. */
static int blade_px(float x, float y, Vector2 a, Vector2 b, float bow, float thick)
{
    float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy, len = sqrtf(len2);
    float u = ((x - a.x) * dx + (y - a.y) * dy) / len2;
    float d, w;
    if (u < -0.02f || u > 1.02f)
        return 0;
    u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
    d = ((x - a.x) * -dy + (y - a.y) * dx) / len - bow * sinf(PI * u); /* signed, across the stroke */
    w = thick * powf(sinf(PI * u), 0.6f) + 0.45f;
    if (fabsf(d) > w + 1.0f)
        return 0;
    if (fabsf(d) > w)
        return 1;
    if (fabsf(d) < w * 0.32f)
        return 4;
    return d > w * 0.35f ? 2 : 3;
}

static void build_mark_images(Image *x_out, Image *o_out)
{
    const int S = MARK_PX;
    Image xi = GenImageColor(S, S, BLANK), oi = GenImageColor(S, S, BLANK);
    Color body_x = pieces_side_color('X'), body_o = pieces_side_color('O');
    float c = S / 2.0f, ro = S / 2.0f - 1.5f, ri = ro - 6.0f;
    int x, y;

    for (y = 0; y < S; y++)
        for (x = 0; x < S; x++) {
            float fx = x + 0.5f, fy = y + 0.5f;
            /* X: the stroke drawn later wins where they cross, so it reads as a cut over a cut. */
            int k1 = blade_px(fx, fy, (Vector2){2.5f, 2.5f}, (Vector2){S - 2.5f, S - 2.5f}, 1.2f, 3.4f);
            int k2 = blade_px(fx, fy, (Vector2){S - 2.5f, 2.5f}, (Vector2){2.5f, S - 2.5f}, -1.2f, 3.4f);
            int k = k2 ? (k1 > k2 && k2 == 1 ? k1 : k2) : k1;
            Color cx = k == 1 ? X_DEEP : (k == 2 ? X_SHADE : (k == 3 ? body_x : X_HOT));
            float r = sqrtf((fx - c) * (fx - c) + (fy - c) * (fy - c));
            float ang = atan2f(fy - c, fx - c) * RAD2DEG; /* -180..180, y down: top is -90 */
            if (k)
                ImageDrawPixel(&xi, x, y, cx);

            /* O: outline, body, lit top rim, shaded inner bottom, a glint. */
            if (r >= ri - 1.0f && r <= ro + 1.0f) {
                Color co = (r < ri || r > ro) ? O_DEEP : body_o;
                if (r >= ro - 1.6f && r <= ro && ang < -25.0f && ang > -165.0f)
                    co = O_LIGHT;
                if (r >= ri && r <= ri + 1.4f && ang > 20.0f && ang < 160.0f)
                    co = O_SHADE;
                if (r >= ri && r <= ro && ang > 30.0f && ang < 150.0f && r > ro - 1.2f)
                    co = O_SHADE;
                ImageDrawPixel(&oi, x, y, co);
            }
        }
    /* The glint on the O's upper left. */
    ImageDrawPixel(&oi, (int)(c - ro * 0.62f), (int)(c - ro * 0.62f), WHITE);
    ImageDrawPixel(&oi, (int)(c - ro * 0.62f) + 1, (int)(c - ro * 0.62f), WHITE);
    ImageDrawPixel(&oi, (int)(c - ro * 0.62f), (int)(c - ro * 0.62f) + 1, O_LIGHT);
    *x_out = xi;
    *o_out = oi;
}

void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha)
{
    Texture2D tex = mark == 'X' ? x_px : o_px;
    /* One texel per game pixel at scale 1, centered on the cell (on the grid). */
    float w = (float)tex.width * UI_PX * scale, h = (float)tex.height * UI_PX * scale;
    Vector2 c = {cell.x + cell.width / 2.0f, cell.y + cell.height / 2.0f};
    Rectangle box = {ui_snap(c.x - w / 2.0f), ui_snap(c.y - h / 2.0f), w, h};
    Rectangle src = {0, 0, (float)tex.width, (float)tex.height};

    if ((mark != 'X' && mark != 'O') || tex.id == 0)
        return;
    /* A shadow of the sprite itself, a game pixel down and left, then the sprite. */
    DrawTexturePro(tex, src, (Rectangle){box.x - UI_PX, box.y + UI_PX, w, h}, (Vector2){0, 0}, 0.0f,
                   fade((Color){20, 12, 30, 255}, alpha * 0.85f));
    DrawTexturePro(tex, src, box, (Vector2){0, 0}, 0.0f, fade(WHITE, alpha));
}
