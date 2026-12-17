#include "gfx/ui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/sfx.h"
#include "gfx/fx.h"

/* ---- Text on the pixel grid ------------------------------------------------------
 * Three tiers, picked by the size asked for:
 *   size < 12   TINY:  monogram at 1.5 canvas px per font pixel (capitals 10.5 px)
 *   size < 20   SMALL: monogram, 2 canvas px per font pixel (capitals 14 px)
 *   size < 40   BODY:  Born2bSporty at one font pixel per game pixel (capitals 9)
 *   size >= 40  BIG:   No Continue at the size asked (a smooth display face)
 * Text is centered in a box `size` tall starting at pos.y, and its position
 * snaps to the grid. */

#define SMALL_FILE "assets/fonts/monogram.ttf"
#define BODY_FILE "assets/fonts/Born2bSportyFS.otf"
#define BIG_FILE  "assets/fonts/gomarice_no_continue.ttf"
#define SMALL_RASTER 13     /* monogram at one texel a font pixel (12.66, rounded up) */
#define BODY_RASTER 72      /* Born2bSporty is 18 px a line per font pixel: 4 texels each */
#define BODY_DRAW   54.0f   /* drawn so one font pixel is 3 canvas px */
#define BIG_RASTER  96
#define SMALL_BELOW 20.0f
#define BIG_FROM    40.0f

static Font small, body, big;
static int small_owned, body_owned, big_owned;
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

/* monogram by Vinicius Menezio (datagoblin.itch.io/monogram, CC0). At
 * SMALL_RASTER its letters land a hair off whole texels, which leaves faint
 * edges: turn every texel fully on or off, so small text stays sharp. */
static Font small_font(void)
{
    if (small.texture.id == 0) {
        small = load_or_default(SMALL_FILE, SMALL_RASTER, &small_owned);
        if (small_owned) {
            Image img = LoadImageFromTexture(small.texture);
            int i;
            if (img.data && img.format == PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA) {
                unsigned char *p = img.data;   /* gray, alpha, gray, alpha... */
                for (i = 1; i < img.width * img.height * 2; i += 2)
                    p[i] = p[i] > 127 ? 255 : 0;
                UpdateTexture(small.texture, img.data);
            }
            UnloadImage(img);
            /* Off the exact texel edges: some window sizes put a screen pixel's
             * middle right on one, and rounding could pick either side. */
            for (i = 0; i < small.glyphCount; i++) {
                small.recs[i].x += 1.0f / 1024.0f;
                small.recs[i].y -= 1.0f / 1024.0f;
            }
        }
        SetTextureFilter(small.texture, TEXTURE_FILTER_POINT);   /* hard font pixels */
    }
    return small;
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
    if (small_owned)
        UnloadFont(small);
    if (body_owned)
        UnloadFont(body);
    if (big_owned)
        UnloadFont(big);
    small = body = big = (Font){0};
    small_owned = body_owned = big_owned = 0;
}

/* Small text is drawn at SMALL_PX canvas px per font pixel, finer than the UI
 * grid so small labels stay light and readable. Capitals sit on rows 3-9 of
 * a line, and every character is 6 font pixels wide, the last one blank. */
#define SMALL_PX 2.0f
#define TINY_PX  1.5f   /* the same font a quarter smaller, for sizes under TINY_BELOW */
#define TINY_BELOW 12.0f

static float small_px(float size) { return size < TINY_BELOW ? TINY_PX : SMALL_PX; }

static float small_width(const char *s, float px)
{
    Font f = small_font();
    return *s ? MeasureTextEx(f, s, (float)f.baseSize * px, 0.0f).x - px : 0.0f;
}

static void small_draw(const char *s, float x, float y, Color c, float px)
{
    Font f = small_font();
    DrawTextEx(f, s, (Vector2){ floorf(x), floorf(y) }, (float)f.baseSize * px, 0.0f, c);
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

/* ---- Icons ---- */

#define MAX_ICONS 32

/* The icons loaded so far: the art, and its shape in white for flat draws. */
static struct { const char *name; Texture2D art, shape; } icons[MAX_ICONS];
static int icon_n;

static Texture2D icon_texture(const char *name, int flat)
{
    Image img;
    int i;

    for (i = 0; i < icon_n; i++)
        if (strcmp(icons[i].name, name) == 0)
            return flat ? icons[i].shape : icons[i].art;
    if (icon_n == MAX_ICONS)
        return (Texture2D){0};
    icon_n++;
    icons[i].name = name;
    img = LoadImage(TextFormat("assets/sprites/icons/%s.png", name));
    if (img.data) {   /* a missing file is in the log, and draws nothing */
        Color *p;
        int k;
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        icons[i].art = LoadTextureFromImage(img);
        p = img.data;
        for (k = 0; k < img.width * img.height; k++)
            p[k].r = p[k].g = p[k].b = 255;
        icons[i].shape = LoadTextureFromImage(img);
        SetTextureFilter(icons[i].art, TEXTURE_FILTER_POINT);
        SetTextureFilter(icons[i].shape, TEXTURE_FILTER_POINT);
        UnloadImage(img);
    }
    return flat ? icons[i].shape : icons[i].art;
}

void ui_icons_unload(void)
{
    while (icon_n > 0) {
        icon_n--;
        UnloadTexture(icons[icon_n].art);
        UnloadTexture(icons[icon_n].shape);
        icons[icon_n].art = icons[icon_n].shape = (Texture2D){0};
    }
}

float ui_icon_width(const char *name, float px) { return (float)icon_texture(name, 0).width * px; }
float ui_icon_height(const char *name, float px) { return (float)icon_texture(name, 0).height * px; }

static void icon_draw(Texture2D t, Vector2 pos, float px, Color tint)
{
    DrawTexturePro(t, (Rectangle){ 0, 0, (float)t.width, (float)t.height },
                   (Rectangle){ floorf(pos.x), floorf(pos.y), (float)t.width * px, (float)t.height * px },
                   (Vector2){ 0, 0 }, 0.0f, tint);
}

void ui_icon_draw(const char *name, Vector2 pos, float px, float alpha)
{
    icon_draw(icon_texture(name, 0), pos, px, fx_fade(WHITE, alpha));
}

void ui_icon_draw_flat(const char *name, Vector2 pos, float px, Color c, float alpha)
{
    icon_draw(icon_texture(name, 1), pos, px, fx_fade(c, alpha));
}

void ui_panel(Rectangle r, float alpha)
{
    r = ui_snap_rect(r);
    DrawRectangleRec((Rectangle){ r.x - 6, r.y + 6, r.width, r.height }, fx_fade((Color){ 0, 0, 0, 90 }, alpha));
    DrawRectangleRec(r, fx_fade(UI_PANEL, alpha));
    DrawRectangleLinesEx(r, UI_PX, fx_fade((Color){ 255, 255, 255, 30 }, alpha));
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

int ui_button(Rectangle r, const char *label, Font font, float size, const char *icon,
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
        top = fx_mix(top, WHITE, 0.12f);
        bottom = fx_mix(bottom, WHITE, 0.12f);
    }
    DrawRectangleRec((Rectangle){ r.x - 6, r.y + 6, r.width, r.height }, fx_fade(UI_INK, alpha));
    DrawRectangleGradientV((int)b.x, (int)b.y, (int)b.width, (int)b.height, fx_fade(top, alpha), fx_fade(bottom, alpha));
    DrawRectangle((int)b.x, (int)(b.y + b.height - 12), (int)b.width, 6, fx_fade((Color){ 255, 255, 255, 40 }, alpha));
    DrawRectangleLinesEx(b, 3.0f, fx_fade(UI_INK, alpha));

    if (icon) {
        float ih = ui_icon_height(icon, px);
        float iy = floorf(b.y + (b.height - ih) / 2.0f);
        /* The icon gets the same hard shadow as the label. */
        ui_icon_draw_flat(icon, (Vector2){ x - 3, iy + 3 }, px, UI_INK, alpha);
        ui_icon_draw(icon, (Vector2){ x, iy }, px, alpha);
        x += iw + gap;
    }
    ui_draw_text(font, label, (Vector2){ x - shadow_for(size), y + shadow_for(size) }, size, spacing, fx_fade(UI_INK, alpha));
    ui_draw_text(font, label, (Vector2){ x, y }, size, spacing, fx_fade(UI_CREAM, alpha));

    return ui_clicked(r);
}

const char *ui_dots(float time) { return "..." + (3 - (int)(time * 2.0f) % 4); }

void ui_shadow_text(const char *s, float cx, float y, float size, Color c, float a)
{
    Font font = ui_font();
    float spacing = size / 10.0f;
    float shadow = shadow_for(size);
    Vector2 m = ui_measure_text(font, s, size, spacing);
    float x = ui_snap(cx - m.x / 2.0f);
    ui_draw_text(font, s, (Vector2){ x - shadow, y + shadow }, size, spacing, fx_fade(UI_INK, a));
    ui_draw_text(font, s, (Vector2){ x, y }, size, spacing, fx_fade(c, a));
}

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

    DrawRectangleRec((Rectangle){ box.x - 3, box.y + 3, box.width, box.height }, fx_fade(UI_INK, a));
    DrawRectangleRec(box, fx_fade(on ? UI_GOLD : (hover ? (Color){ 70, 56, 110, 255 } : (Color){ 44, 34, 74, 255 }), a));
    DrawRectangleLinesEx(box, UI_PX, fx_fade(UI_INK, a));
    if (on)
        ui_icon_draw("tick", (Vector2){ box.x + (box.width - 7.0f * UI_PX) / 2.0f, box.y + (box.height - 6.0f * UI_PX) / 2.0f },
                     UI_PX, a);
    ui_draw_text(font, label, (Vector2){ tx - shadow_for(size), ty + shadow_for(size) }, size, spacing, fx_fade(UI_INK, a));
    ui_draw_text(font, label, (Vector2){ tx, ty }, size, spacing, fx_fade(hover ? WHITE : UI_CREAM, a));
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
            Color col = k == 0 ? fx_fade(UI_INK, a) : fx_fade(c, a);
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

    DrawRectangleRec((Rectangle){ r.x - 2.0f * UI_PX, r.y + 2.0f * UI_PX, r.width, r.height }, fx_fade(UI_INK, 0.8f * a));
    DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height, fx_fade((Color){ 30, 22, 50, 236 }, a),
                           fx_fade((Color){ 12, 8, 22, 236 }, a));

    /* The header band: the accent, darker toward its foot, with drifting stripes. */
    DrawRectangleGradientV((int)band.x, (int)band.y, (int)band.width, (int)band.height,
                           fx_fade(ColorLerp(accent, UI_INK, 0.25f), a), fx_fade(ColorLerp(accent, UI_INK, 0.6f), a));
    off = ui_snap(fmodf(time * 9.0f, period));
    for (k = -band_h - period; k < band.width; k += period)
        diag_band(band, band.x + k + off, 3.0f * UI_PX, fx_fade(WHITE, 0.07f * a));
    /* Every few seconds a shine sweeps across. */
    ph = fmodf(time, 3.4f) / 0.7f;
    if (ph < 1.0f) {
        float x = band.x - band_h + ph * (band.width + band_h * 2.0f);
        diag_band(band, ui_snap(x), 4.0f * UI_PX, fx_fade(WHITE, 0.22f * sinf(PI * ph) * a));
        diag_band(band, ui_snap(x + 6.0f * UI_PX), UI_PX, fx_fade(WHITE, 0.16f * sinf(PI * ph) * a));
    }
    DrawRectangleRec((Rectangle){ band.x, band.y, band.width, UI_PX }, fx_fade(fx_mix(accent, WHITE, 0.35f), 0.7f * a));
    DrawRectangleRec((Rectangle){ band.x, band.y + band_h - UI_PX, band.width, UI_PX }, fx_fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ band.x, band.y + band_h, band.width, UI_PX }, fx_fade(accent, 0.35f * a));

    DrawRectangleLinesEx(r, UI_PX, fx_fade(UI_INK, a));
    DrawRectangleLinesEx((Rectangle){ r.x + UI_PX, r.y + band_h + UI_PX, r.width - 2.0f * UI_PX, r.height - band_h - 2.0f * UI_PX },
                         UI_PX, fx_fade(WHITE, 0.05f * a));
    corner_brackets(r, fx_mix(accent, WHITE, 0.2f), a);
}

void ui_tab(Rectangle r, Color fill, const char *text, float size, Color text_color, float a)
{
    r = ui_snap_rect(r);
    notched((Rectangle){ r.x - UI_PX, r.y - UI_PX, r.width + 2.0f * UI_PX, r.height + 2.0f * UI_PX }, fx_fade(UI_INK, a));
    notched(r, fx_fade(fill, a));
    DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y, r.width - 2.0f * UI_PX, UI_PX }, fx_fade(fx_mix(fill, WHITE, 0.4f), a));
    DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y + r.height - UI_PX, r.width - 2.0f * UI_PX, UI_PX },
                     fx_fade(ColorLerp(fill, UI_INK, 0.35f), a));
    if (text) {   /* flat on the plate: no drop shadow */
        Vector2 m = ui_measure_text(ui_font(), text, size, size / 10.0f);
        ui_draw_text(ui_font(), text, (Vector2){ ui_snap(r.x + (r.width - m.x) / 2.0f), r.y + (r.height - size) / 2.0f },
                     size, size / 10.0f, fx_fade(text_color, a));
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
            DrawRectangleRec((Rectangle){ tx - UI_PX, ty + UI_PX, len, UI_PX }, fx_fade(UI_INK, a));
            DrawRectangleRec((Rectangle){ tx, ty, len, UI_PX }, fx_fade(tail, a));
        }
    ui_tab(r, fill, NULL, size, UI_INK, a);
    if (text) {
        Vector2 m = ui_measure_text(ui_font(), text, size, size / 10.0f);
        ui_draw_text(ui_font(), text, (Vector2){ ui_snap(cx - m.x / 2.0f), r.y + (r.height - size) / 2.0f }, size,
                     size / 10.0f, fx_fade(UI_INK, a));
    }
}

void ui_well(Rectangle r, Color strip, float a)
{
    r = ui_snap_rect(r);
    DrawRectangleRec(r, fx_fade((Color){ 6, 4, 14, 190 }, a));
    DrawRectangleRec((Rectangle){ r.x, r.y, r.width, UI_PX }, fx_fade(UI_INK, a));            /* inner shadow */
    DrawRectangleRec((Rectangle){ r.x, r.y, UI_PX, r.height }, fx_fade(UI_INK, a));
    DrawRectangleRec((Rectangle){ r.x, r.y + r.height - UI_PX, r.width, UI_PX }, fx_fade(WHITE, 0.08f * a));
    DrawRectangleRec((Rectangle){ r.x + r.width - UI_PX, r.y, UI_PX, r.height }, fx_fade(WHITE, 0.08f * a));
    if (strip.a)
        DrawRectangleRec((Rectangle){ r.x + UI_PX, r.y + UI_PX, r.width - 2.0f * UI_PX, 2.0f * UI_PX }, fx_fade(strip, a));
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
