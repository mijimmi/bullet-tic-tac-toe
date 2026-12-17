#include "gfx/fx.h"

#include <math.h>
#include <string.h>

#include "rlgl.h"

static unsigned seed = 12345u;

void fx_seed(unsigned s) { seed = s ? s : 1u; }

float fx_rand(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) / 16777216.0f;
}

float fx_range(float a, float b) { return a + (b - a) * fx_rand(); }
float fx_sign(void) { return fx_rand() < 0.5f ? -1.0f : 1.0f; }
float fx_clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
float fx_ease_out(float t) { t = 1.0f - fx_clamp01(t); return 1.0f - t * t * t; }

float fx_hash(int a, int b)
{
    unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFFu) / 16777215.0f;
}

Color fx_fade(Color c, float a)
{
    c.a = (unsigned char)((float)c.a * fx_clamp01(a));
    return c;
}

Color fx_alpha(Color c, float a)
{
    c.a = (unsigned char)(fx_clamp01(a) * 255.0f);
    return c;
}

Color fx_mix(Color a, Color b, float t)
{
    Color c;
    t = fx_clamp01(t);
    c.r = (unsigned char)((float)a.r + ((float)b.r - (float)a.r) * t);
    c.g = (unsigned char)((float)a.g + ((float)b.g - (float)a.g) * t);
    c.b = (unsigned char)((float)a.b + ((float)b.b - (float)a.b) * t);
    c.a = (unsigned char)((float)a.a + ((float)b.a - (float)a.a) * t);
    return c;
}

int fx_displace(Vector2 *pts, int n, int max, float off, float min_seg, float decay)
{
    static Vector2 tmp[FX_MAX_PTS];
    float dx = pts[n - 1].x - pts[0].x, dy = pts[n - 1].y - pts[0].y;
    float len = sqrtf(dx * dx + dy * dy);

    if (max > FX_MAX_PTS)
        max = FX_MAX_PTS;
    while (2 * n - 1 <= max && len / (float)(n - 1) >= min_seg) {
        int i, m = 0;
        for (i = 0; i < n - 1; i++) {
            Vector2 a = pts[i], b = pts[i + 1];
            float sx = b.x - a.x, sy = b.y - a.y, l = sqrtf(sx * sx + sy * sy), o = fx_range(-off, off);
            if (l < 0.001f)
                l = 1.0f;
            tmp[m++] = a;
            tmp[m++] = (Vector2){ (a.x + b.x) / 2 - sy / l * o, (a.y + b.y) / 2 + sx / l * o };
        }
        tmp[m++] = pts[n - 1];
        memcpy(pts, tmp, (size_t)m * sizeof *pts);
        n = m;
        off *= decay;
    }
    return n;
}

/* ---- Layers ---------------------------------------------------------------- */

void fx_layer_begin(fx_layer *l, Rectangle view, float pix, int transparent)
{
    /* Start on the canvas's pixel grid, so effect pixels line up with everything else. */
    float gx = floorf(view.x / pix) * pix, gy = floorf(view.y / pix) * pix;
    view.width += view.x - gx;
    view.height += view.y - gy;
    view.x = gx;
    view.y = gy;
    int w = (int)ceilf(view.width / pix) + 2, h = (int)ceilf(view.height / pix) + 2;

    if (w != l->w || h != l->h || l->rt.id == 0) {
        if (l->rt.id)
            UnloadRenderTexture(l->rt);
        l->rt = LoadRenderTexture(w, h);
        SetTextureFilter(l->rt.texture, TEXTURE_FILTER_POINT);   /* hard pixels */
        l->w = w;
        l->h = h;
    }
    l->view = view;
    l->pix = pix;
    l->transparent = transparent;

    BeginTextureMode(l->rt);
    if (transparent) {
        ClearBackground(BLANK);
        /* Premultiplied alpha into a see-through texture, so soft pixels
         * don't pick up dark fringes when it's drawn. */
        rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA,
                                  RL_FUNC_ADD, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    } else {
        ClearBackground(BLACK);
    }
}

void fx_layer_end(fx_layer *l)
{
    if (l->transparent)
        EndBlendMode();
    EndTextureMode();
}

void fx_layer_draw(const fx_layer *l)
{
    if (l->rt.id == 0)
        return;
    if (l->transparent)
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTexturePro(l->rt.texture, (Rectangle){ 0, 0, (float)l->w, -(float)l->h },
                   (Rectangle){ l->view.x, l->view.y, (float)l->w * l->pix, (float)l->h * l->pix },
                   (Vector2){ 0, 0 }, 0.0f, WHITE);
    if (l->transparent)
        EndBlendMode();
}

void fx_layer_unload(fx_layer *l)
{
    if (l->rt.id)
        UnloadRenderTexture(l->rt);
    memset(l, 0, sizeof *l);
}

Vector2 fx_to(const fx_layer *l, Vector2 p)
{
    return (Vector2){ (p.x - l->view.x) / l->pix, (p.y - l->view.y) / l->pix };
}

Vector2 fx_to_px(const fx_layer *l, Vector2 p)
{
    Vector2 q = fx_to(l, p);
    return (Vector2){ floorf(q.x) + 0.5f, floorf(q.y) + 0.5f };
}

void fx_sheet_load(fx_sheet *s)
{
    if (s->loaded)
        return;
    s->loaded = 1;   /* even if it fails: don't try again every frame */
    s->tex = LoadTexture(TextFormat("assets/animations/%s.png", s->name));
    SetTextureFilter(s->tex, TEXTURE_FILTER_POINT);   /* hard pixels */
}

void fx_sheet_draw(fx_sheet *s, int i, Vector2 c, float px, float alpha)
{
    float w = (float)s->w, h = (float)s->h;
    int cols;

    fx_sheet_load(s);
    cols = s->tex.width / s->w;
    if (i < 0 || i >= cols * (s->tex.height / s->h))
        return;
    DrawTexturePro(s->tex, (Rectangle){ (float)(i % cols) * w, (float)(i / cols) * h, w, h },
                   (Rectangle){ floorf(c.x - w * px / 2.0f), floorf(c.y - h * px / 2.0f), w * px, h * px },
                   (Vector2){ 0, 0 }, 0.0f, fx_fade(WHITE, alpha));
}

void fx_sheet_unload(fx_sheet *s)
{
    UnloadTexture(s->tex);
    s->tex = (Texture2D){0};
    s->loaded = 0;
}

void fx_ink(const fx_layer *l, const Vector2 *p, int from, int to, float r, Color c)
{
    int i;
    if (from < 0)
        from = 0;
    if (to <= from)
        return;
    if (r <= 0.6f) {
        for (i = from; i < to; i++)
            DrawLineV(fx_to_px(l, p[i]), fx_to_px(l, p[i + 1]), c);
        return;
    }
    for (i = from; i < to; i++)
        DrawLineEx(fx_to(l, p[i]), fx_to(l, p[i + 1]), r * 2.0f, c);
    for (i = from; i <= to; i++)
        DrawCircleV(fx_to(l, p[i]), r, c);
}
