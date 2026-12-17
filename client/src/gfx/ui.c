#include "gfx/ui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/sfx.h"

/* ---- Text on the pixel grid ------------------------------------------------------
 * Three tiers, picked by the size asked for:
 *   size < 12   TINY:  monogram at 1.5 canvas px per font pixel (capitals 10.5 px)
 *   size < 20   SMALL: monogram, 2 canvas px per font pixel (capitals 14 px)
 *   size < 40   BODY:  Born2bSporty at one font pixel per game pixel (capitals 9)
 *   size >= 40  BIG:   No Continue at the size asked (a smooth display face)
 * Text is centered in a box `size` tall starting at pos.y, as before, and
 * its position snaps to the grid. */

#define BODY_FILE "assets/fonts/Born2bSportyFS.otf"
#define BIG_FILE  "assets/fonts/gomarice_no_continue.ttf"
#define BODY_RASTER 72      /* Born2bSporty is 18 px a line per font pixel: 4 texels each */
#define BODY_DRAW   54.0f   /* drawn so one font pixel is 3 canvas px */
#define BIG_RASTER  96
#define SMALL_BELOW 20.0f
#define BIG_FROM    40.0f

static Font body, big;
static int body_owned, big_owned;
static float body_cap_top, body_cap_h;   /* canvas px from the draw position, at BODY_DRAW */

float ui_snap(float v) { return roundf(v / UI_PX) * UI_PX; }

Rectangle ui_snap_rect(Rectangle r)
{
    return (Rectangle){ ui_snap(r.x), ui_snap(r.y), ui_snap(r.width), ui_snap(r.height) };
}

static Font load_or_default(const char *file, int size, int *owned)
{
    Font f = LoadFontEx(file, size, NULL, 0);
    *owned = f.texture.id != 0 && f.texture.id != GetFontDefault().texture.id;
    if (!*owned) {
        TraceLog(LOG_WARNING, "ui: %s didn't load, using the built-in font", file);
        f = GetFontDefault();
    }
    return f;
}

Font ui_font(void)
{
    if (body.texture.id == 0) {
        body = load_or_default(BODY_FILE, BODY_RASTER, &body_owned);
        SetTextureFilter(body.texture, TEXTURE_FILTER_POINT);   /* hard font pixels */
        {
            int h = GetGlyphIndex(body, 'H');
            float k = BODY_DRAW / (float)body.baseSize;
            body_cap_top = (float)body.glyphs[h].offsetY * k;
            body_cap_h = body.recs[h].height * k;
        }
    }
    return body;
}

Font ui_display_font(void)
{
    if (big.texture.id == 0) {
        big = load_or_default(BIG_FILE, BIG_RASTER, &big_owned);
        if (big_owned) {
            /* Lift every glyph so a capital's middle sits halfway down the size. */
            int h = GetGlyphIndex(big, 'H'), i;
            float mid = (float)big.glyphs[h].offsetY + big.recs[h].height / 2.0f;
            int lift = (int)roundf(mid - (float)big.baseSize / 2.0f);
            for (i = 0; i < big.glyphCount; i++)
                big.glyphs[i].offsetY -= lift;
            GenTextureMipmaps(&big.texture);
            SetTextureFilter(big.texture, TEXTURE_FILTER_TRILINEAR);
        }
    }
    return big;
}

void ui_font_unload(void)
{
    if (body_owned)
        UnloadFont(body);
    if (big_owned)
        UnloadFont(big);
    body = big = (Font){0};
    body_owned = big_owned = 0;
}

/* The small font: monogram by Vinicius Menezio (datagoblin.itch.io/monogram,
 * CC0), ASCII 32-126. Each glyph is 12 rows of 5 pixels, bit 0 = leftmost;
 * capitals sit on rows 3-9, descenders reach row 11. Monospaced: 6 pixels
 * a character. Drawn at SMALL_PX canvas px per font pixel, finer than the
 * UI grid so small labels stay light and readable. */
#define SMALL_PX 2.0f
#define TINY_PX  1.5f   /* the same font a quarter smaller, for sizes under TINY_BELOW */
#define TINY_BELOW 12.0f
#define SMALL_ADV 6
static const unsigned char SMALL[95][12] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, /* ' ' */
    {0, 0, 0, 4, 4, 4, 4, 4, 0, 4, 0, 0}, /* '!' */
    {0, 0, 0, 10, 10, 10, 0, 0, 0, 0, 0, 0}, /* '"' */
    {0, 0, 0, 0, 10, 31, 10, 10, 31, 10, 0, 0}, /* '#' */
    {0, 0, 0, 4, 30, 5, 14, 20, 15, 4, 0, 0}, /* '$' */
    {0, 0, 0, 17, 17, 8, 4, 2, 17, 17, 0, 0}, /* '%' */
    {0, 0, 0, 6, 9, 9, 30, 9, 9, 22, 0, 0}, /* '&' */
    {0, 0, 0, 4, 4, 4, 0, 0, 0, 0, 0, 0}, /* "'" */
    {0, 0, 0, 8, 4, 4, 4, 4, 4, 8, 0, 0}, /* '(' */
    {0, 0, 0, 2, 4, 4, 4, 4, 4, 2, 0, 0}, /* ')' */
    {0, 0, 0, 0, 4, 21, 14, 21, 4, 0, 0, 0}, /* '*' */
    {0, 0, 0, 0, 4, 4, 31, 4, 4, 0, 0, 0}, /* '+' */
    {0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 2, 0}, /* ',' */
    {0, 0, 0, 0, 0, 0, 31, 0, 0, 0, 0, 0}, /* '-' */
    {0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 0, 0}, /* '.' */
    {0, 0, 0, 16, 16, 8, 4, 2, 1, 1, 0, 0}, /* '/' */
    {0, 0, 0, 14, 17, 25, 21, 19, 17, 14, 0, 0}, /* '0' */
    {0, 0, 0, 4, 6, 4, 4, 4, 4, 31, 0, 0}, /* '1' */
    {0, 0, 0, 14, 17, 16, 8, 4, 2, 31, 0, 0}, /* '2' */
    {0, 0, 0, 14, 17, 16, 12, 16, 17, 14, 0, 0}, /* '3' */
    {0, 0, 0, 18, 18, 17, 31, 16, 16, 16, 0, 0}, /* '4' */
    {0, 0, 0, 31, 1, 15, 16, 16, 17, 14, 0, 0}, /* '5' */
    {0, 0, 0, 14, 1, 1, 15, 17, 17, 14, 0, 0}, /* '6' */
    {0, 0, 0, 31, 16, 16, 8, 4, 4, 4, 0, 0}, /* '7' */
    {0, 0, 0, 14, 17, 17, 14, 17, 17, 14, 0, 0}, /* '8' */
    {0, 0, 0, 14, 17, 17, 30, 16, 17, 14, 0, 0}, /* '9' */
    {0, 0, 0, 0, 4, 4, 0, 0, 4, 4, 0, 0}, /* ':' */
    {0, 0, 0, 0, 4, 4, 0, 0, 4, 4, 2, 0}, /* ';' */
    {0, 0, 0, 0, 24, 6, 1, 6, 24, 0, 0, 0}, /* '<' */
    {0, 0, 0, 0, 0, 31, 0, 31, 0, 0, 0, 0}, /* '=' */
    {0, 0, 0, 0, 3, 12, 16, 12, 3, 0, 0, 0}, /* '>' */
    {0, 0, 0, 14, 17, 16, 8, 4, 0, 4, 0, 0}, /* '?' */
    {0, 0, 0, 14, 25, 21, 21, 25, 1, 14, 0, 0}, /* '@' */
    {0, 0, 0, 14, 17, 17, 17, 31, 17, 17, 0, 0}, /* 'A' */
    {0, 0, 0, 15, 17, 17, 15, 17, 17, 15, 0, 0}, /* 'B' */
    {0, 0, 0, 14, 17, 1, 1, 1, 17, 14, 0, 0}, /* 'C' */
    {0, 0, 0, 15, 17, 17, 17, 17, 17, 15, 0, 0}, /* 'D' */
    {0, 0, 0, 31, 1, 1, 15, 1, 1, 31, 0, 0}, /* 'E' */
    {0, 0, 0, 31, 1, 1, 15, 1, 1, 1, 0, 0}, /* 'F' */
    {0, 0, 0, 14, 17, 1, 29, 17, 17, 14, 0, 0}, /* 'G' */
    {0, 0, 0, 17, 17, 17, 31, 17, 17, 17, 0, 0}, /* 'H' */
    {0, 0, 0, 31, 4, 4, 4, 4, 4, 31, 0, 0}, /* 'I' */
    {0, 0, 0, 16, 16, 16, 16, 17, 17, 14, 0, 0}, /* 'J' */
    {0, 0, 0, 17, 9, 5, 3, 5, 9, 17, 0, 0}, /* 'K' */
    {0, 0, 0, 1, 1, 1, 1, 1, 1, 31, 0, 0}, /* 'L' */
    {0, 0, 0, 17, 27, 21, 17, 17, 17, 17, 0, 0}, /* 'M' */
    {0, 0, 0, 17, 17, 19, 21, 25, 17, 17, 0, 0}, /* 'N' */
    {0, 0, 0, 14, 17, 17, 17, 17, 17, 14, 0, 0}, /* 'O' */
    {0, 0, 0, 15, 17, 17, 15, 1, 1, 1, 0, 0}, /* 'P' */
    {0, 0, 0, 14, 17, 17, 17, 17, 17, 14, 24, 0}, /* 'Q' */
    {0, 0, 0, 15, 17, 17, 15, 17, 17, 17, 0, 0}, /* 'R' */
    {0, 0, 0, 14, 17, 1, 14, 16, 17, 14, 0, 0}, /* 'S' */
    {0, 0, 0, 31, 4, 4, 4, 4, 4, 4, 0, 0}, /* 'T' */
    {0, 0, 0, 17, 17, 17, 17, 17, 17, 14, 0, 0}, /* 'U' */
    {0, 0, 0, 17, 17, 17, 17, 10, 10, 4, 0, 0}, /* 'V' */
    {0, 0, 0, 17, 17, 17, 17, 21, 27, 17, 0, 0}, /* 'W' */
    {0, 0, 0, 17, 17, 10, 4, 10, 17, 17, 0, 0}, /* 'X' */
    {0, 0, 0, 17, 17, 10, 4, 4, 4, 4, 0, 0}, /* 'Y' */
    {0, 0, 0, 31, 16, 8, 4, 2, 1, 31, 0, 0}, /* 'Z' */
    {0, 0, 0, 12, 4, 4, 4, 4, 4, 12, 0, 0}, /* '[' */
    {0, 0, 0, 1, 1, 2, 4, 8, 16, 16, 0, 0}, /* '\\' */
    {0, 0, 0, 6, 4, 4, 4, 4, 4, 6, 0, 0}, /* ']' */
    {0, 0, 0, 4, 10, 17, 0, 0, 0, 0, 0, 0}, /* '^' */
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 31, 0, 0}, /* '_' */
    {0, 0, 0, 2, 4, 0, 0, 0, 0, 0, 0, 0}, /* '`' */
    {0, 0, 0, 0, 0, 30, 17, 17, 17, 30, 0, 0}, /* 'a' */
    {0, 0, 0, 1, 1, 15, 17, 17, 17, 15, 0, 0}, /* 'b' */
    {0, 0, 0, 0, 0, 14, 17, 1, 17, 14, 0, 0}, /* 'c' */
    {0, 0, 0, 16, 16, 30, 17, 17, 17, 30, 0, 0}, /* 'd' */
    {0, 0, 0, 0, 0, 14, 17, 31, 1, 14, 0, 0}, /* 'e' */
    {0, 0, 0, 12, 18, 2, 15, 2, 2, 2, 0, 0}, /* 'f' */
    {0, 0, 0, 0, 0, 30, 17, 17, 17, 30, 16, 14}, /* 'g' */
    {0, 0, 0, 1, 1, 15, 17, 17, 17, 17, 0, 0}, /* 'h' */
    {0, 0, 0, 4, 0, 6, 4, 4, 4, 31, 0, 0}, /* 'i' */
    {0, 0, 0, 16, 0, 24, 16, 16, 16, 16, 17, 14}, /* 'j' */
    {0, 0, 0, 1, 1, 17, 9, 7, 9, 17, 0, 0}, /* 'k' */
    {0, 0, 0, 3, 2, 2, 2, 2, 2, 28, 0, 0}, /* 'l' */
    {0, 0, 0, 0, 0, 15, 21, 21, 21, 21, 0, 0}, /* 'm' */
    {0, 0, 0, 0, 0, 15, 17, 17, 17, 17, 0, 0}, /* 'n' */
    {0, 0, 0, 0, 0, 14, 17, 17, 17, 14, 0, 0}, /* 'o' */
    {0, 0, 0, 0, 0, 15, 17, 17, 17, 15, 1, 1}, /* 'p' */
    {0, 0, 0, 0, 0, 30, 17, 17, 17, 30, 16, 16}, /* 'q' */
    {0, 0, 0, 0, 0, 13, 19, 1, 1, 1, 0, 0}, /* 'r' */
    {0, 0, 0, 0, 0, 30, 1, 14, 16, 15, 0, 0}, /* 's' */
    {0, 0, 0, 2, 2, 15, 2, 2, 2, 28, 0, 0}, /* 't' */
    {0, 0, 0, 0, 0, 17, 17, 17, 17, 30, 0, 0}, /* 'u' */
    {0, 0, 0, 0, 0, 17, 17, 17, 10, 4, 0, 0}, /* 'v' */
    {0, 0, 0, 0, 0, 17, 17, 21, 21, 10, 0, 0}, /* 'w' */
    {0, 0, 0, 0, 0, 17, 10, 4, 10, 17, 0, 0}, /* 'x' */
    {0, 0, 0, 0, 0, 17, 17, 17, 17, 30, 16, 14}, /* 'y' */
    {0, 0, 0, 0, 0, 31, 8, 4, 2, 31, 0, 0}, /* 'z' */
    {0, 0, 0, 8, 4, 4, 2, 4, 4, 8, 0, 0}, /* '{' */
    {0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 0, 0}, /* '|' */
    {0, 0, 0, 2, 4, 4, 8, 4, 4, 2, 0, 0}, /* '}' */
    {0, 0, 0, 0, 0, 18, 13, 0, 0, 0, 0, 0}, /* '~' */
};

static float small_px(float size) { return size < TINY_BELOW ? TINY_PX : SMALL_PX; }

static float small_width(const char *s, float px)
{
    size_t n = strlen(s);
    return n ? ((float)n * SMALL_ADV - 1.0f) * px : 0.0f;
}

static void small_draw(const char *s, float x, float y, Color c, float px)
{
    x = floorf(x);
    y = floorf(y);
    for (; *s; s++, x += SMALL_ADV * px) {
        unsigned char ch = (unsigned char)*s;
        int r, k;
        if (ch < 32 || ch > 126)
            continue;
        for (r = 0; r < 12; r++)
            for (k = 0; k < 5; k++)
                if (SMALL[ch - 32][r] & (1u << k))
                    DrawRectangleRec((Rectangle){ x + (float)k * px, y + (float)r * px, px, px }, c);
    }
}

/* A hard shadow one font pixel deep, whatever the tier. */
static float shadow_for(float size)
{
    return size < SMALL_BELOW ? small_px(size) : (size < BIG_FROM ? UI_PX : 2.0f * UI_PX);
}

static int ours(Font f)
{
    return f.texture.id != 0 && (f.texture.id == ui_font().texture.id || f.texture.id == ui_display_font().texture.id);
}

Vector2 ui_measure_text(Font f, const char *s, float size, float spacing)
{
    if (!ours(f))
        return MeasureTextEx(f, s, size, spacing);
    if (size < SMALL_BELOW)
        return (Vector2){ small_width(s, small_px(size)), size };
    if (size < BIG_FROM)
        return (Vector2){ ui_snap(MeasureTextEx(ui_font(), s, BODY_DRAW, 0.0f).x), size };
    return (Vector2){ MeasureTextEx(ui_display_font(), s, size, spacing).x, size };
}

void ui_draw_text(Font f, const char *s, Vector2 pos, float size, float spacing, Color c)
{
    if (!ours(f)) {
        DrawTextEx(f, s, pos, size, spacing, c);
        return;
    }
    if (size < SMALL_BELOW) {
        /* Capitals (rows 3-9) centered in the box. */
        float px = small_px(size);
        small_draw(s, pos.x, pos.y + (size - 7.0f * px) / 2.0f - 3.0f * px, c, px);
    } else if (size < BIG_FROM) {
        float cap = ui_snap(pos.y + (size - body_cap_h) / 2.0f);
        (void)ui_font();
        DrawTextEx(body, s, (Vector2){ ui_snap(pos.x), cap - body_cap_top }, BODY_DRAW, 0.0f, c);
    } else {
        DrawTextEx(ui_display_font(), s, (Vector2){ ui_snap(pos.x), ui_snap(pos.y) }, size, spacing, c);
    }
}

static Color fade(Color c, float a)
{
    a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    c.a = (unsigned char)((float)c.a * a);
    return c;
}

static Color lighten(Color c, float t)
{
    c.r = (unsigned char)(c.r + (255 - c.r) * t);
    c.g = (unsigned char)(c.g + (255 - c.g) * t);
    c.b = (unsigned char)(c.b + (255 - c.b) * t);
    return c;
}

/* Icon pixels are whole game pixels (px rounds to a multiple of UI_PX), or
 * 2 px to sit with the small font. */
static float icon_px(float px) { return px <= 2.0f ? 2.0f : fmaxf(UI_PX, ui_snap(px)); }

#define ICON_DIR "assets/sprites/icons"
#define MAX_ICONS 32

/* PNGs found for named icons: the art, and its shape in white for flat draws. */
static struct { const char *name; int tried; Texture2D tex, flat; } icon_png[MAX_ICONS];
static int icon_png_n;

static Image icon_rows_image(const ui_icon *icon)
{
    int w = 0, x, y;
    Image img;
    for (y = 0; y < icon->height; y++)
        if ((int)strlen(icon->rows[y]) > w)
            w = (int)strlen(icon->rows[y]);
    img = GenImageColor(w, icon->height, BLANK);
    for (y = 0; y < icon->height; y++)
        for (x = 0; icon->rows[y][x]; x++) {
            const char *k = strchr(icon->keys, icon->rows[y][x]);
            if (icon->rows[y][x] != '.' && icon->rows[y][x] != ' ' && k)
                ImageDrawPixel(&img, x, y, icon->palette[k - icon->keys]);
        }
    return img;
}

static Texture2D icon_texture(const ui_icon *icon, int flat)
{
    int i;
    if (!icon->name)
        return (Texture2D){0};
    for (i = 0; i < icon_png_n; i++)
        if (strcmp(icon_png[i].name, icon->name) == 0)
            return flat ? icon_png[i].flat : icon_png[i].tex;
    if (icon_png_n == MAX_ICONS)
        return (Texture2D){0};
    i = icon_png_n++;
    icon_png[i].name = icon->name;
    icon_png[i].tried = 1;
    {
        const char *path = TextFormat("%s/%s.png", ICON_DIR, icon->name);
        if (FileExists(path)) {
            Image img = LoadImage(path), sil;
            int x, y;
            ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            sil = ImageCopy(img);
            for (y = 0; y < sil.height; y++)
                for (x = 0; x < sil.width; x++) {
                    Color c = GetImageColor(sil, x, y);
                    ImageDrawPixel(&sil, x, y, (Color){ 255, 255, 255, c.a });
                }
            icon_png[i].tex = LoadTextureFromImage(img);
            icon_png[i].flat = LoadTextureFromImage(sil);
            SetTextureFilter(icon_png[i].tex, TEXTURE_FILTER_POINT);
            SetTextureFilter(icon_png[i].flat, TEXTURE_FILTER_POINT);
            UnloadImage(img);
            UnloadImage(sil);
        }
    }
    return flat ? icon_png[i].flat : icon_png[i].tex;
}

void ui_icons_unload(void)
{
    int i;
    for (i = 0; i < icon_png_n; i++) {
        if (icon_png[i].tex.id)
            UnloadTexture(icon_png[i].tex);
        if (icon_png[i].flat.id)
            UnloadTexture(icon_png[i].flat);
    }
    icon_png_n = 0;
}

int ui_icon_export(const ui_icon *icon, const char *dir)
{
    Image img;
    int ok;
    if (!icon->name)
        return 0;
    MakeDirectory(TextFormat("%s/icons", dir));
    img = icon_rows_image(icon);
    ok = ExportImage(img, TextFormat("%s/icons/%s.png", dir, icon->name));
    UnloadImage(img);
    return ok;
}

float ui_icon_width(const ui_icon *icon, float px)
{
    Texture2D t = icon_texture(icon, 0);
    size_t w = 0;
    int y;
    px = icon_px(px);
    if (t.id)
        return (float)t.width * px;
    for (y = 0; y < icon->height; y++)
        if (strlen(icon->rows[y]) > w)
            w = strlen(icon->rows[y]);
    return (float)w * px;
}

float ui_icon_height(const ui_icon *icon, float px)
{
    Texture2D t = icon_texture(icon, 0);
    px = icon_px(px);
    return (float)(t.id ? t.height : icon->height) * px;
}

static void icon_draw(const ui_icon *icon, Vector2 pos, float px, const Color *flat, float alpha)
{
    Texture2D t = icon_texture(icon, flat != NULL);
    int x, y;
    px = icon_px(px);
    pos.x = floorf(pos.x);
    pos.y = floorf(pos.y);
    if (t.id) {
        DrawTexturePro(t, (Rectangle){ 0, 0, (float)t.width, (float)t.height },
                       (Rectangle){ pos.x, pos.y, (float)t.width * px, (float)t.height * px }, (Vector2){ 0, 0 }, 0.0f,
                       fade(flat ? *flat : WHITE, alpha));
        return;
    }
    for (y = 0; y < icon->height; y++)
        for (x = 0; icon->rows[y][x]; x++) {
            const char *k = strchr(icon->keys, icon->rows[y][x]);
            if (icon->rows[y][x] == '.' || icon->rows[y][x] == ' ' || !k)
                continue;
            DrawRectangleRec((Rectangle){ pos.x + (float)x * px, pos.y + (float)y * px, px, px },
                             fade(flat ? *flat : icon->palette[k - icon->keys], alpha));
        }
}

void ui_icon_draw(const ui_icon *icon, Vector2 pos, float px, float alpha) { icon_draw(icon, pos, px, NULL, alpha); }

void ui_icon_draw_flat(const ui_icon *icon, Vector2 pos, float px, Color c, float alpha)
{
    icon_draw(icon, pos, px, &c, alpha);
}

void ui_panel(Rectangle r, float alpha)
{
    r = ui_snap_rect(r);
    DrawRectangleRec((Rectangle){ r.x - 6, r.y + 6, r.width, r.height }, fade((Color){ 0, 0, 0, 90 }, alpha));
    DrawRectangleRec(r, fade(UI_PANEL, alpha));
    DrawRectangleLinesEx(r, UI_PX, fade((Color){ 255, 255, 255, 30 }, alpha));
}

int ui_clicked(Rectangle r)
{
    return IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), r);
}

int ui_pressed(Rectangle r)
{
    if (!ui_clicked(r))
        return 0;
    sfx_play(SFX_BUTTON);
    return 1;
}

int ui_button(Rectangle r, const char *label, Font font, float size, const ui_icon *icon,
              Color top, Color bottom, float alpha)
{
    int hover, down;
    float lift;
    r = ui_snap_rect(r);
    hover = CheckCollisionPointRec(GetMousePosition(), r);
    down = hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    lift = down ? 0.0f : (hover ? 2.0f * UI_PX : UI_PX);   /* rises off its shadow, a pixel at a time */
    Rectangle b = { r.x + lift, r.y - lift, r.width, r.height };
    float spacing = size * 0.14f, gap = 12.0f, px = floorf(size / 10.0f);
    Vector2 m = ui_measure_text(font, label, size, spacing);
    if (ours(font) && size >= SMALL_BELOW && m.x > r.width - 8.0f * UI_PX) {   /* too wide: the small tier */
        size = 15.0f;
        m = ui_measure_text(font, label, size, spacing);
    }
    float iw = icon ? ui_icon_width(icon, px) : 0.0f;
    float total = m.x + (icon ? iw + gap : 0.0f);
    float x = floorf(b.x + (b.width - total) / 2.0f), y = floorf(b.y + (b.height - size) / 2.0f);

    if (hover) {
        top = lighten(top, 0.12f);
        bottom = lighten(bottom, 0.12f);
    }
    DrawRectangleRec((Rectangle){ r.x - 6, r.y + 6, r.width, r.height }, fade(UI_INK, alpha));
    DrawRectangleGradientV((int)b.x, (int)b.y, (int)b.width, (int)b.height, fade(top, alpha), fade(bottom, alpha));
    DrawRectangle((int)b.x, (int)(b.y + b.height - 12), (int)b.width, 6, fade((Color){ 255, 255, 255, 40 }, alpha));
    DrawRectangleLinesEx(b, 3.0f, fade(UI_INK, alpha));

    if (icon) {
        float ih = ui_icon_height(icon, px);
        float iy = floorf(b.y + (b.height - ih) / 2.0f);
        /* The icon gets the same hard shadow as the label. */
        ui_icon_draw_flat(icon, (Vector2){ x - 3, iy + 3 }, px, UI_INK, alpha);
        ui_icon_draw(icon, (Vector2){ x, iy }, px, alpha);
        x += iw + gap;
    }
    ui_draw_text(font, label, (Vector2){ x - shadow_for(size), y + shadow_for(size) }, size, spacing, fade(UI_INK, alpha));
    ui_draw_text(font, label, (Vector2){ x, y }, size, spacing, fade(UI_CREAM, alpha));

    return ui_clicked(r);
}

void ui_shadow_text(const char *s, float cx, float y, float size, Color c, float a)
{
    Font font = ui_font();
    float spacing = size / 10.0f;
    float shadow = shadow_for(size);
    Vector2 m = ui_measure_text(font, s, size, spacing);
    float x = ui_snap(cx - m.x / 2.0f);
    ui_draw_text(font, s, (Vector2){ x - shadow, y + shadow }, size, spacing, fade(UI_INK, a));
    ui_draw_text(font, s, (Vector2){ x, y }, size, spacing, fade(c, a));
}

/* A chunky pixel tick, 7 x 6 icon pixels. */
static const char *const TICK_ROWS[6];
static const ui_icon TICK = { TICK_ROWS, 6, "#", &UI_INK, "tick" };

int ui_export_icons(const char *dir) { return ui_icon_export(&TICK, dir); }

static const char *const TICK_ROWS[6] = {
    "......#",
    ".....##",
    "#...##.",
    "##.##..",
    ".###...",
    "..#....",
};

Rectangle ui_checkbox_rect(Rectangle box, const char *label, float size)
{
    Vector2 m = ui_measure_text(ui_font(), label, size, size / 10.0f);
    box = ui_snap_rect(box);
    return (Rectangle){ box.x, box.y, box.width + 4.0f * UI_PX + m.x, box.height };
}

void ui_checkbox_draw(Rectangle box, const char *label, float size, int on, float a)
{
    Font font = ui_font();
    Rectangle hit = ui_checkbox_rect(box, label, size);
    float spacing = size / 10.0f;
    int hover = CheckCollisionPointRec(GetMousePosition(), hit);
    float tx, ty;
    box = ui_snap_rect(box);
    tx = box.x + box.width + 4.0f * UI_PX;
    ty = box.y + (box.height - size) / 2.0f;

    DrawRectangleRec((Rectangle){ box.x - 3, box.y + 3, box.width, box.height }, fade(UI_INK, a));
    DrawRectangleRec(box, fade(on ? UI_GOLD : (hover ? (Color){ 70, 56, 110, 255 } : (Color){ 44, 34, 74, 255 }), a));
    DrawRectangleLinesEx(box, UI_PX, fade(UI_INK, a));
    if (on) {
        float px = UI_PX;
        ui_icon_draw(&TICK, (Vector2){ box.x + (box.width - 7.0f * px) / 2.0f, box.y + (box.height - 6.0f * px) / 2.0f }, px, a);
    }
    ui_draw_text(font, label, (Vector2){ tx - shadow_for(size), ty + shadow_for(size) }, size, spacing, fade(UI_INK, a));
    ui_draw_text(font, label, (Vector2){ tx, ty }, size, spacing, fade(hover ? WHITE : UI_CREAM, a));
}

/* ---- Cards ------------------------------------------------------------------ */

/* A rectangle with its corners notched by one grid pixel. */
static void notched(Rectangle r, Color c)
{
    DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y, r.width - 2.0f * UI_PX, r.height }, c);
    DrawRectangleRec((Rectangle){ r.x, r.y + UI_PX, r.width, r.height - 2.0f * UI_PX }, c);
}

/* '/' stripes across r, one grid row at a time so the edges stay pixel-hard.
 * period / width in canvas px, offset shifts them along. */
static void diag_band(Rectangle r, float x0, float width, Color c)
{
    int rows = (int)(r.height / UI_PX), j;
    for (j = 0; j < rows; j++) {
        float y = r.y + (float)j * UI_PX;
        float a = x0 + (float)(rows - 1 - j) * UI_PX, b = a + width;
        if (a < r.x)
            a = r.x;
        if (b > r.x + r.width)
            b = r.x + r.width;
        if (b > a)
            DrawRectangleRec((Rectangle){ a, y, b - a, UI_PX }, c);
    }
}

static void corner_brackets(Rectangle r, Color c, float a)
{
    const float L = 6.0f * UI_PX, T = UI_PX;
    Rectangle o = { r.x - UI_PX, r.y - UI_PX, r.width + 2.0f * UI_PX, r.height + 2.0f * UI_PX };
    float xs[2] = { o.x, o.x + o.width - T }, ys[2] = { o.y, o.y + o.height - T };
    float hx[2] = { o.x, o.x + o.width - L }, vy[2] = { o.y, o.y + o.height - L };
    int i, k;
    for (k = 0; k < 2; k++) /* ink shadow, then the color */
        for (i = 0; i < 4; i++) {
            float d = k == 0 ? UI_PX : 0.0f;
            Color col = k == 0 ? fade(UI_INK, a) : fade(c, a);
            DrawRectangleRec((Rectangle){ hx[i & 1] - d, ys[i >> 1] + d, L, T }, col);
            DrawRectangleRec((Rectangle){ xs[i & 1] - d, vy[i >> 1] + d, T, L }, col);
        }
}

void ui_card(Rectangle r, Color accent, float band_h, float time, float a)
{
    Rectangle band;
    const float period = 10.0f * UI_PX;
    float off, k, ph;

    r = ui_snap_rect(r);
    band_h = ui_snap(band_h);
    band = (Rectangle){ r.x, r.y, r.width, band_h };

    DrawRectangleRec((Rectangle){ r.x - 2.0f * UI_PX, r.y + 2.0f * UI_PX, r.width, r.height }, fade(UI_INK, 0.8f * a));
    DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height, fade((Color){ 30, 22, 50, 236 }, a),
                           fade((Color){ 12, 8, 22, 236 }, a));

    /* The header band: the accent, darker toward its foot, with drifting stripes. */
    DrawRectangleGradientV((int)band.x, (int)band.y, (int)band.width, (int)band.height,
                           fade(ColorLerp(accent, UI_INK, 0.25f), a), fade(ColorLerp(accent, UI_INK, 0.6f), a));
    off = ui_snap(fmodf(time * 9.0f, period));
    for (k = -band_h - period; k < band.width; k += period)
        diag_band(band, band.x + k + off, 3.0f * UI_PX, fade(WHITE, 0.07f * a));
    /* Every few seconds a shine sweeps across. */
    ph = fmodf(time, 3.4f) / 0.7f;
    if (ph < 1.0f) {
        float x = band.x - band_h + ph * (band.width + band_h * 2.0f);
        diag_band(band, ui_snap(x), 4.0f * UI_PX, fade(WHITE, 0.22f * sinf(PI * ph) * a));
        diag_band(band, ui_snap(x + 6.0f * UI_PX), UI_PX, fade(WHITE, 0.16f * sinf(PI * ph) * a));
    }
    DrawRectangleRec((Rectangle){ band.x, band.y, band.width, UI_PX }, fade(lighten(accent, 0.35f), 0.7f * a));
    DrawRectangleRec((Rectangle){ band.x, band.y + band_h - UI_PX, band.width, UI_PX }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ band.x, band.y + band_h, band.width, UI_PX }, fade(accent, 0.35f * a));

    DrawRectangleLinesEx(r, UI_PX, fade(UI_INK, a));
    DrawRectangleLinesEx((Rectangle){ r.x + UI_PX, r.y + band_h + UI_PX, r.width - 2.0f * UI_PX, r.height - band_h - 2.0f * UI_PX },
                         UI_PX, fade(WHITE, 0.05f * a));
    corner_brackets(r, lighten(accent, 0.2f), a);
}

void ui_tab(Rectangle r, Color fill, const char *text, float size, Color text_color, float a)
{
    r = ui_snap_rect(r);
    notched((Rectangle){ r.x - UI_PX, r.y - UI_PX, r.width + 2.0f * UI_PX, r.height + 2.0f * UI_PX }, fade(UI_INK, a));
    notched(r, fade(fill, a));
    DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y, r.width - 2.0f * UI_PX, UI_PX }, fade(lighten(fill, 0.4f), a));
    DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y + r.height - UI_PX, r.width - 2.0f * UI_PX, UI_PX },
                     fade(ColorLerp(fill, UI_INK, 0.35f), a));
    if (text) {   /* flat on the plate: no drop shadow */
        Vector2 m = ui_measure_text(ui_font(), text, size, size / 10.0f);
        ui_draw_text(ui_font(), text, (Vector2){ ui_snap(r.x + (r.width - m.x) / 2.0f), r.y + (r.height - size) / 2.0f },
                     size, size / 10.0f, fade(text_color, a));
    }
}

void ui_ribbon(float cx, float y, float w, float h, Color fill, const char *text, float size, float a)
{
    Rectangle r = ui_snap_rect((Rectangle){ cx - w / 2.0f, y, w, h });
    Color tail = ColorLerp(fill, UI_INK, 0.4f);
    int rows = (int)(r.height / UI_PX), half = rows / 2, i, side;
    const float L = 5.0f * UI_PX;

    /* Forked tails behind the plate, a grid pixel lower. */
    for (side = 0; side < 2; side++)
        for (i = 0; i < rows; i++) {
            float cut = (float)(half - abs(i - half)) * UI_PX * 0.67f;   /* the V notch */
            float len = L - ui_snap(cut) + 2.0f * UI_PX;
            float ty = r.y + UI_PX * 2.0f + (float)i * UI_PX;
            float tx = side == 0 ? r.x - len + 2.0f * UI_PX : r.x + r.width - 2.0f * UI_PX;
            DrawRectangleRec((Rectangle){ tx - UI_PX, ty + UI_PX, len, UI_PX }, fade(UI_INK, a));
            DrawRectangleRec((Rectangle){ tx, ty, len, UI_PX }, fade(tail, a));
        }
    ui_tab(r, fill, NULL, size, UI_INK, a);
    if (text) {
        Vector2 m = ui_measure_text(ui_font(), text, size, size / 10.0f);
        ui_draw_text(ui_font(), text, (Vector2){ ui_snap(cx - m.x / 2.0f), r.y + (r.height - size) / 2.0f }, size,
                     size / 10.0f, fade(UI_INK, a));
    }
}

void ui_well(Rectangle r, Color strip, float a)
{
    r = ui_snap_rect(r);
    DrawRectangleRec(r, fade((Color){ 6, 4, 14, 190 }, a));
    DrawRectangleRec((Rectangle){ r.x, r.y, r.width, UI_PX }, fade(UI_INK, a));            /* inner shadow */
    DrawRectangleRec((Rectangle){ r.x, r.y, UI_PX, r.height }, fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ r.x, r.y + r.height - UI_PX, r.width, UI_PX }, fade(WHITE, 0.08f * a));
    DrawRectangleRec((Rectangle){ r.x + r.width - UI_PX, r.y, UI_PX, r.height }, fade(WHITE, 0.08f * a));
    if (strip.a)
        DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y + UI_PX, r.width - 2.0f * UI_PX, 2.0f * UI_PX }, fade(strip, a));
}

float ui_fit_text(const char *s, float max_w, float size, char *out, int n, const char **text)
{
    int len;
    *text = s;
    if (ui_measure_text(ui_font(), s, size, size / 10.0f).x <= max_w)
        return size;
    if (ui_measure_text(ui_font(), s, 15.0f, 1.5f).x <= max_w)
        return 15.0f;
    len = (int)strlen(s);
    if (len > n - 2)
        len = n - 2;
    for (; len > 1; len--) {
        memcpy(out, s, (size_t)len);
        out[len] = '.';
        out[len + 1] = '\0';
        if (ui_measure_text(ui_font(), out, 15.0f, 1.5f).x <= max_w)
            break;
    }
    if (len <= 1) {
        out[0] = s[0];
        out[1] = '.';
        out[2] = '\0';
    }
    *text = out;
    return 15.0f;
}
