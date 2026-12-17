#include "scenes/title.h"

#include <math.h>
#include <string.h>

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/pieces.h"
#include "gfx/ui.h"
#include "rlgl.h"

/* ---- Layout (on the SCREEN_W x SCREEN_H canvas; main.c scales it) -------- */

#define LOGO_W      280.0f   /* logo files are 640 wide: drawn at this width */
#define LOGO_Y      28.0f
#define LOGO_TOCK_Y 323.0f   /* word offsets inside the 640-wide logo */
#define LOGO_FOES_Y 596.0f

/* The slash drawn through TICK, in logo_tick.png pixels: y = CUT_Y0 + CUT_SLOPE * x.
 * Once the word lands, the top half slides down along it. */
#define CUT_Y0      265.6f
#define CUT_SLOPE   (-0.4154f)
#define SLICE_DIST  22.0f    /* how far the top half slides, image pixels */
#define SLICE_DELAY 0.04f    /* after TICK lands */
#define SLICE_LEN   0.16f
#define HIT_FLASH   0.18f    /* the word flashes white when it's cut or smashed */

#define KNIGHT_H    600.0f
#define SAMURAI_H   640.0f

#define PANEL_Y     444.0f
#define FIELD_X     160.0f
#define FIELD_Y     486.0f
#define FIELD_W     320.0f
#define FIELD_H     54.0f
#define BUTTON_Y    592.0f
#define BUTTON_H    58.0f
#define PLAY_SIZE   44.0f    /* header font size on the Play button */
#define CORNER_W    120.0f   /* SETTINGS over CREDITS */
#define CORNER_H    36.0f
#define CORNER_GAP  15.0f    /* from the window's bottom right corner, and between them */

/* ---- Intro timing (seconds) ----------------------------------------------- */

#define WORD_SLAM   0.30f    /* each logo word scales down onto the screen */
#define TICK_AT     0.15f
#define TOCK_AT     0.40f
#define FOES_AT     0.65f
#define FOES_IN     1.05f    /* characters slide in from the sides */
#define FOES_SLIDE  0.55f
#define UI_AT       1.35f    /* name box + button fade in */
#define UI_FADE     0.35f
#define INTRO_END   (UI_AT + UI_FADE)

/* ---- Colors ---------------------------------------------------------------- */

static const Color INK      = { 30, 22, 38, 255 };   /* outlines + shadows, like the logo */
static const Color CREAM    = { 255, 240, 226, 255 };
static const Color CORAL    = { 236, 104, 104, 255 };
static const Color PLUM     = { 122, 38, 92, 255 };
static const Color LAVENDER = { 150, 140, 255, 255 };

static const Rectangle FIELD  = { FIELD_X, FIELD_Y, FIELD_W, FIELD_H };
static const Rectangle BUTTON = { FIELD_X, BUTTON_Y, FIELD_W, BUTTON_H };

/* ---- Helpers --------------------------------------------------------------- */

static Texture2D load_art(const char *path)
{
    Texture2D tex = LoadTexture(path);
    /* The art is stored at about 2x, so mipmaps keep it smooth when scaled down. */
    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
    return tex;
}

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static float ease_out_cubic(float t) { t = 1.0f - t; return 1.0f - t * t * t; }

static Color fade(Color c, float a) { c.a = (unsigned char)((float)c.a * clamp01(a)); return c; }

static Color mix(Color a, Color b, float t)
{
    Color c;
    c.r = (unsigned char)(a.r + (b.r - a.r) * t);
    c.g = (unsigned char)(a.g + (b.g - a.g) * t);
    c.b = (unsigned char)(a.b + (b.b - a.b) * t);
    c.a = (unsigned char)(a.a + (b.a - a.a) * t);
    return c;
}

static int is_nick_char(int ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

/* A key on the name box, each a little different; deleting sounds duller. */
static void key_sound(float pitch)
{
    sfx_play_at(SFX_TYPE, 1.0f, pitch * (float)GetRandomValue(92, 108) / 100.0f);
}

static void say(title_scene *t, const char *message, int shake)
{
    t->message = message;
    t->message_time = 2.2f;
    if (shake)
        t->shake = 0.35f;
}

static void draw_font_centered(Font font, const char *text, float cx, float y, float size, float spacing, Color color)
{
    Vector2 m = ui_measure_text(font, text, size, spacing);
    ui_draw_text(font, text, (Vector2){ floorf(cx - m.x / 2), floorf(y) }, size, spacing, color);
}

static void draw_text_centered(const char *text, float cx, float y, float size, float spacing, Color color)
{
    Font font = ui_font();
    Vector2 m = ui_measure_text(font, text, size, spacing);
    ui_draw_text(font, text, (Vector2){ floorf(cx - m.x / 2), floorf(y) }, size, spacing, color);
}

/* ---- Intro + idle animation ------------------------------------------------ */

/* 1 when a word has landed, 0 before it starts. */
static float word_progress(float time, float start) { return clamp01((time - start) / WORD_SLAM); }

/* Short screen shake right after each logo word lands. */
static Vector2 impact_shake(float time)
{
    const float lands[3] = { TICK_AT + WORD_SLAM, TOCK_AT + WORD_SLAM, FOES_AT + WORD_SLAM };
    float amp = 0.0f;
    int i;

    for (i = 0; i < 3; i++) {
        float since = time - lands[i];
        if (since >= 0.0f && since < 0.2f)
            amp = 7.0f * (1.0f - since / 0.2f);
    }
    return (Vector2){ sinf(time * 97.0f) * amp, cosf(time * 71.0f) * amp };
}

/* After the intro, TICK and TOCK take turns pulsing once a second,
 * in time with the clock hand behind them. */
static float tick_tock_pulse(float time, int which)
{
    float phase;
    if (time < INTRO_END)
        return 0.0f;
    if (((int)floorf(time) & 1) != which)
        return 0.0f;
    phase = time - floorf(time);
    return phase < 0.22f ? 1.0f - phase / 0.22f : 0.0f;
}

/* Where a logo word is on screen this frame (it slams down from big, then
 * pulses); returns its opacity, 0 before it starts. */
static float logo_word_rect(Texture2D tex, float y_offset, float time, float start, float pulse, Rectangle *dst)
{
    float p = word_progress(time, start);
    float s = LOGO_W / 640.0f;
    float h = (float)tex.height * s;
    float scale = 1.0f + 1.3f * (1.0f - p) * (1.0f - p) * (1.0f - p) + 0.045f * pulse;
    float cx = SCREEN_W / 2.0f, cy = LOGO_Y + y_offset * s + h / 2;

    dst->width = LOGO_W * scale;
    dst->height = h * scale;
    dst->x = cx - dst->width / 2;
    dst->y = cy - dst->height / 2;
    return p;
}

static void draw_logo_word(Texture2D tex, float y_offset, float time, float start, float pulse)
{
    Rectangle dst;
    float p = logo_word_rect(tex, y_offset, time, start, pulse, &dst);
    if (p > 0.0f)
        DrawTexturePro(tex, (Rectangle){ 0, 0, (float)tex.width, (float)tex.height }, dst,
                       (Vector2){ 0, 0 }, 0.0f, fade(WHITE, p * 2.5f));
}

/* A four-cornered piece of a texture (corners in image pixels: top-left,
 * bottom-left, bottom-right, top-right), drawn where the whole texture
 * would fill dst, moved by off (screen pixels). */
static void draw_texture_piece(Texture2D tex, Rectangle dst, const Vector2 uv[4], Vector2 off, Color tint)
{
    int i;
    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    for (i = 0; i < 4; i++) {
        rlTexCoord2f(uv[i].x / (float)tex.width, uv[i].y / (float)tex.height);
        rlVertex2f(dst.x + uv[i].x * dst.width / (float)tex.width + off.x,
                   dst.y + uv[i].y * dst.height / (float)tex.height + off.y);
    }
    rlEnd();
    rlSetTexture(0);
}

/* TICK, cut in two along its slash: the top half slides down the cut. */
static void draw_tick_sliced(const title_scene *t)
{
    Texture2D tex = t->tick;
    float w = (float)tex.width, h = (float)tex.height;
    float yl = CUT_Y0, yr = CUT_Y0 + CUT_SLOPE * w;
    float since = t->time - (TICK_AT + WORD_SLAM + SLICE_DELAY);
    float slide = SLICE_DIST * ease_out_cubic(clamp01(since / SLICE_LEN));
    float n = sqrtf(1.0f + CUT_SLOPE * CUT_SLOPE);
    const Vector2 top[4] = { { 0, 0 }, { 0, yl }, { w, yr }, { w, 0 } };
    const Vector2 bottom[4] = { { 0, yl }, { 0, h }, { w, h }, { w, yr } };
    Rectangle dst;
    Vector2 off;
    float p = logo_word_rect(tex, 0.0f, t->time, TICK_AT, tick_tock_pulse(t->time, 0), &dst);
    float k = dst.width / w, flash;

    if (p <= 0.0f)
        return;
    /* Down the slope is left along the cut. */
    off = (Vector2){ -slide / n * k, -CUT_SLOPE * slide / n * k };

    draw_texture_piece(tex, dst, bottom, (Vector2){ 0, 0 }, fade(WHITE, p * 2.5f));
    draw_texture_piece(tex, dst, top, off, fade(WHITE, p * 2.5f));

    flash = since >= 0.0f && since < HIT_FLASH ? 1.0f - since / HIT_FLASH : 0.0f;
    if (flash > 0.0f) {
        /* The word flashes, and the blade's streak runs along the cut. */
        Vector2 a = { dst.x - 30.0f, dst.y + (yl - CUT_SLOPE * 30.0f / k) * k };
        Vector2 b = { dst.x + dst.width + 30.0f, dst.y + (yr + CUT_SLOPE * 30.0f / k) * k };
        BeginBlendMode(BLEND_ADDITIVE);
        draw_texture_piece(tex, dst, bottom, (Vector2){ 0, 0 }, fade(WHITE, 0.55f * flash));
        draw_texture_piece(tex, dst, top, off, fade(WHITE, 0.55f * flash));
        EndBlendMode();
        DrawLineEx(a, b, 4.0f * flash + 1.0f, fade(WHITE, flash));
    }
}

/* TOCK: clean until it lands, then the knight's ring is smashed into it. */
static void draw_tock_smashed(const title_scene *t)
{
    float since = t->time - (TOCK_AT + WORD_SLAM);
    Texture2D tex = since >= 0.0f ? t->tock_smashed : t->tock;
    Rectangle dst;
    float p = logo_word_rect(tex, LOGO_TOCK_Y, t->time, TOCK_AT, tick_tock_pulse(t->time, 1), &dst);
    Rectangle src = { 0, 0, (float)tex.width, (float)tex.height };

    if (p <= 0.0f)
        return;
    DrawTexturePro(tex, src, dst, (Vector2){ 0, 0 }, 0.0f, fade(WHITE, p * 2.5f));
    if (since >= 0.0f && since < HIT_FLASH) {
        BeginBlendMode(BLEND_ADDITIVE);
        DrawTexturePro(tex, src, dst, (Vector2){ 0, 0 }, 0.0f, fade(WHITE, 0.6f * (1.0f - since / HIT_FLASH)));
        EndBlendMode();
    }
}

/* Where the two characters are this frame (canvas pixels). Returns how far
 * they've slid in, 0..1. */
static float character_rects(const title_scene *t, Rectangle *k, Rectangle *sm)
{
    float in = ease_out_cubic(clamp01((t->time - FOES_IN) / FOES_SLIDE));
    Rectangle v = backdrop_view();

    /* A window wider than the canvas has free space at the sides. Use it:
     * move the two out from behind the logo and panel and draw them a bit
     * bigger, feet planted near the bottom. At the canvas's own shape
     * (room = 0) this is the original layout. */
    float spare = fmaxf(0.0f, (v.width - SCREEN_W) / 2.0f);
    float room = clamp01(spare / 320.0f);
    float shift = 0.35f * fminf(spare, 320.0f);
    float kh = KNIGHT_H * (1.0f + 0.18f * room), sh = SAMURAI_H * (1.0f + 0.12f * room);
    float kw = (float)t->knight.width * kh / (float)t->knight.height;
    float sw = (float)t->samurai.width * sh / (float)t->samurai.height;
    float k_center = -58.0f + (float)t->knight.width * KNIGHT_H / (float)t->knight.height / 2.0f - shift;
    float s_center = SCREEN_W + 52.0f - (float)t->samurai.width * SAMURAI_H / (float)t->samurai.height / 2.0f + shift;
    float k_bottom = 704.0f + 8.0f * room, s_bottom = 674.0f + 38.0f * room;
    float tm = t->time;

    /* Slide in from just past the window's edges (which can be past the canvas). */
    float kx_out = v.x - kw - 20.0f, sx_out = v.x + v.width + 20.0f;
    /* Idle: the knight breathes slow and heavy, the samurai bobs lighter and
     * quicker, both shifting their weight side to side a little. */
    k->x = kx_out + (k_center - kw / 2.0f - kx_out) * in + sinf(tm * 0.85f) * 2.0f;
    k->y = k_bottom - kh + sinf(tm * 1.7f) * 4.0f;
    sm->x = sx_out + (s_center - sw / 2.0f - sx_out) * in + sinf(tm * 1.05f + 0.4f) * 2.5f;
    sm->y = s_bottom - sh + sinf(tm * 2.1f + 1.3f) * 5.0f;
    k->width = kw;
    k->height = kh;
    sm->width = sw;
    sm->height = sh;
    return in;
}

static void draw_characters(const title_scene *t)
{
    Rectangle k, sm;
    if (character_rects(t, &k, &sm) <= 0.0f)
        return;
    rig_draw(&t->knight_rig, k, WHITE);
    rig_draw(&t->samurai_rig, sm, WHITE);
}

/* The parts that move on their own, in each sprite's pixels. Heavy things
 * (hammer, cape, hakama) are slow and damped; light ones (plume, crest,
 * hair) are quick and springy, so they keep moving after the body stops. */
static void build_rigs(title_scene *t)
{
    rig *k = &t->knight_rig, *s = &t->samurai_rig;

    rig_init(k, t->knight);
    /*         center               pivot                radius  Hz    damp  gain  max deg */
    rig_add(k, (Vector2){ 300, 55 },   (Vector2){ 375, 125 },  115, 1.3f, 0.16f, 34, 10);  /* plume */
    rig_add(k, (Vector2){ 120, 215 },  (Vector2){ 170, 390 },  175, 1.5f, 0.32f, 22, 5);   /* hammer head */
    rig_add(k, (Vector2){ 100, 540 },  (Vector2){ 235, 350 },  115, 1.8f, 0.40f, 18, 4);   /* elbow */
    rig_add(k, (Vector2){ 230, 335 },  (Vector2){ 275, 410 },  80,  2.3f, 0.35f, 18, 4);   /* shoulder pad */
    rig_add(k, (Vector2){ 595, 335 },  (Vector2){ 560, 410 },  80,  2.3f, 0.35f, 18, 4);   /* shoulder pad */
    rig_add(k, (Vector2){ 655, 570 },  (Vector2){ 600, 280 },  175, 0.9f, 0.28f, 24, 6);   /* cape, right */
    rig_add(k, (Vector2){ 250, 1085 }, (Vector2){ 330, 820 },  195, 0.8f, 0.28f, 24, 6);   /* cape hem */

    rig_init(s, t->samurai);
    rig_add(s, (Vector2){ 440, 110 },  (Vector2){ 430, 205 },  95,  1.8f, 0.20f, 30, 8);   /* helmet crest */
    rig_add(s, (Vector2){ 530, 360 },  (Vector2){ 500, 285 },  70,  1.6f, 0.18f, 30, 7);   /* hair */
    rig_add(s, (Vector2){ 530, 120 },  (Vector2){ 500, 320 },  150, 1.3f, 0.30f, 20, 4);   /* raised arm */
    rig_add(s, (Vector2){ 110, 220 },  (Vector2){ 230, 300 },  120, 1.4f, 0.30f, 20, 4);   /* other arm */
    rig_add(s, (Vector2){ 590, 560 },  (Vector2){ 520, 300 },  150, 1.1f, 0.24f, 22, 4);   /* sword blade */
    rig_add(s, (Vector2){ 170, 620 },  (Vector2){ 260, 560 },  110, 1.2f, 0.24f, 26, 6);   /* sash */
    rig_add(s, (Vector2){ 470, 820 },  (Vector2){ 400, 600 },  170, 0.9f, 0.28f, 24, 5);   /* hakama */
    rig_add(s, (Vector2){ 100, 960 },  (Vector2){ 180, 800 },  120, 1.2f, 0.30f, 22, 5);   /* bent leg */
    rig_add(s, (Vector2){ 190, 1220 }, (Vector2){ 240, 1000 }, 150, 1.0f, 0.28f, 24, 6);   /* dangling foot */
}

/* The logo's sounds, as each word lands: TICK is cut, TOCK is smashed, and
 * FOES gets both at once, deeper. */
static void logo_sounds(float before, float now)
{
    static const struct { float at; sfx_id id; float volume, pitch; } HITS[] = {
        { TICK_AT + WORD_SLAM,         SFX_SLASH, 1.0f, 1.0f },
        { TOCK_AT + WORD_SLAM,         SFX_SMASH, 0.8f, 1.1f },
        { FOES_AT + WORD_SLAM - 0.05f, SFX_SLASH, 1.0f, 0.85f },   /* the blade gets there with the hammer */
        { FOES_AT + WORD_SLAM,         SFX_SMASH, 1.0f, 0.8f },
    };
    int i;
    for (i = 0; i < (int)(sizeof HITS / sizeof HITS[0]); i++)
        if (before < HITS[i].at && now >= HITS[i].at)
            sfx_play_at(HITS[i].id, HITS[i].volume, HITS[i].pitch);
}

void title_animate(title_scene *t, float dt)
{
    Rectangle k, sm;
    Vector2 shake;

    t->time += dt;
    logo_sounds(t->time - dt, t->time);
    character_rects(t, &k, &sm);
    /* The logo slamming down shakes the screen; the shake jolts them too. */
    shake = impact_shake(t->time);
    rig_update(&t->knight_rig, (Vector2){ k.x + shake.x, k.y + shake.y }, k.height / (float)t->knight.height, dt);
    rig_update(&t->samurai_rig, (Vector2){ sm.x + shake.x, sm.y + shake.y }, sm.height / (float)t->samurai.height, dt);
}

/* ---- Name box + Play button ------------------------------------------------ */

static void draw_name_field(const title_scene *t, float a)
{
    Font font = ui_font();
    float shake = t->shake > 0.0f ? sinf(t->shake * 70.0f) * 9.0f * (t->shake / 0.35f) : 0.0f;
    Rectangle box = { FIELD.x + shake, FIELD.y, FIELD.width, FIELD.height };
    float size = 30.0f, spacing = 3.0f;
    Vector2 m;
    float tx, ty;

    draw_text_centered("ENTER YOUR NAME", SCREEN_W / 2.0f, FIELD_Y - 27.0f, 15.0f, 0.0f, fade(CREAM, a));

    DrawRectangleRec((Rectangle){ box.x - 5, box.y + 5, box.width, box.height }, fade(INK, a));
    DrawRectangleRec(box, fade((Color){ 20, 14, 34, 255 }, a));
    DrawRectangleLinesEx(box, 3.0f, fade(t->shake > 0.0f ? CORAL : LAVENDER, a));

    if (t->nick_len == 0) {
        m = ui_measure_text(font, "nickname", 15.0f, 0.0f);
        ui_draw_text(font, "nickname", (Vector2){ box.x + 18, floorf(box.y + (box.height - m.y) / 2) },
                   15.0f, 0.0f, fade((Color){ 150, 140, 190, 255 }, a * 0.6f));
        m.x = 0.0f;
    } else {
        /* Long names drop to a smaller size so all 16 characters fit. */
        m = ui_measure_text(font, t->nick, size, spacing);
        if (m.x > box.width - 70.0f) {
            size = 15.0f;   /* the small pixel font */
            spacing = 0.0f;
            m = ui_measure_text(font, t->nick, size, spacing);
        }
        ui_draw_text(font, t->nick, (Vector2){ box.x + 18, floorf(box.y + (box.height - m.y) / 2) },
                   size, spacing, fade(WHITE, a));
    }

    /* Blinking caret. */
    tx = box.x + 18 + m.x + (t->nick_len > 0 ? 3.0f : 0.0f);
    ty = ui_snap(box.y + (box.height - 27.0f) / 2);
    if (fmodf(t->time, 1.0f) < 0.55f)
        DrawRectangleRec((Rectangle){ ui_snap(tx), ty, UI_PX, 27.0f }, fade(CORAL, a));

    /* n/16 counter, right side of the box. */
    {
        const char *count = TextFormat("%d/%d", t->nick_len, TTT_MAX_NICK);
        Vector2 cm = ui_measure_text(font, count, 14.0f, 1.0f);
        ui_draw_text(font, count, (Vector2){ box.x + box.width - cm.x - 12, box.y + box.height - cm.y - 8 },
                   14.0f, 1.0f, fade((Color){ 150, 140, 190, 255 }, a));
    }

    if (t->message_time > 0.0f)
        draw_text_centered(t->message, SCREEN_W / 2.0f, FIELD_Y + FIELD_H + 16.0f, 15.0f, 0.0f,
                           fade(CORAL, a * clamp01(t->message_time * 3.0f)));
}

static void draw_play_button(const title_scene *t, float a)
{
    int enabled = t->nick_len > 0;
    int hover = enabled && !t->credits.open && !t->settings.open && CheckCollisionPointRec(GetMousePosition(), BUTTON);
    int down = hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    float lift = down ? 0.0f : (hover ? 3.0f : 1.5f);  /* button rises off its shadow */
    Rectangle b = { BUTTON.x + lift, BUTTON.y - lift, BUTTON.width, BUTTON.height };
    Color top = enabled ? PLUM : (Color){ 70, 60, 84, 255 };
    Color bottom = enabled ? CORAL : (Color){ 104, 92, 116, 255 };

    if (hover) {
        top = mix(top, WHITE, 0.12f);
        bottom = mix(bottom, WHITE, 0.12f);
    }

    DrawRectangleRec((Rectangle){ BUTTON.x - 6, BUTTON.y + 6, BUTTON.width, BUTTON.height }, fade(INK, a));
    DrawRectangleGradientV((int)b.x, (int)b.y, (int)b.width, (int)b.height, fade(top, a), fade(bottom, a));
    /* Lighter band across the lower part, like the stripe on the logo letters. */
    DrawRectangle((int)b.x, (int)(b.y + b.height - 12), (int)b.width, 6,
                  fade(enabled ? (Color){ 255, 255, 255, 40 } : (Color){ 255, 255, 255, 14 }, a));
    DrawRectangleLinesEx(b, 3.0f, fade(INK, a));

    /* Header font, with a hard drop shadow down-left like the logo letters. */
    draw_font_centered(t->header_font, "PLAY", b.x + b.width / 2 - 3, b.y + (b.height - PLAY_SIZE) / 2 + 3,
                       PLAY_SIZE, 6.0f, fade(INK, a));
    draw_font_centered(t->header_font, "PLAY", b.x + b.width / 2, b.y + (b.height - PLAY_SIZE) / 2,
                       PLAY_SIZE, 6.0f, fade(enabled ? CREAM : (Color){ 170, 160, 180, 255 }, a));
}

/* Bottom right of the window, which can be past the canvas. */
static Rectangle credits_button(void)
{
    Rectangle v = backdrop_view();
    return ui_snap_rect((Rectangle){ v.x + v.width - CORNER_W - CORNER_GAP, v.y + v.height - CORNER_H - CORNER_GAP,
                                     CORNER_W, CORNER_H });
}

static Rectangle settings_button(void)
{
    Rectangle r = credits_button();
    r.y -= CORNER_H + CORNER_GAP;
    return r;
}

static void draw_panel(float a)
{
    Rectangle panel = ui_snap_rect((Rectangle){ FIELD_X - 26, PANEL_Y, FIELD_W + 52, BUTTON_Y + BUTTON_H + 30 - PANEL_Y });
    DrawRectangleRec((Rectangle){ panel.x - 9, panel.y + 9, panel.width, panel.height }, fade((Color){ 0, 0, 0, 90 }, a));
    DrawRectangleRec(panel, fade((Color){ 14, 10, 26, 205 }, a));
    DrawRectangleLinesEx(panel, UI_PX, fade((Color){ 255, 255, 255, 30 }, a));
}

/* ---- Public ---------------------------------------------------------------- */

void title_load(title_scene *t)
{
    memset(t, 0, sizeof *t);
    t->knight  = load_art("assets/sprites/char_knight.png");
    t->samurai = load_art("assets/sprites/char_samurai.png");
    t->tick    = load_art("assets/ui/logo_tick.png");
    t->tock    = load_art("assets/ui/logo_tock.png");
    t->tock_smashed = load_art("assets/ui/logo_tock_smashed.png");
    t->foes    = load_art("assets/ui/logo_foes.png");
    build_rigs(t);

    /* Loaded big and scaled down, so it stays sharp when the window is enlarged. */
    t->header_font = ui_display_font();   /* owned by ui.c */
}

void title_unload(title_scene *t)
{
    UnloadTexture(t->knight);
    UnloadTexture(t->samurai);
    UnloadTexture(t->tick);
    UnloadTexture(t->tock);
    UnloadTexture(t->tock_smashed);
    UnloadTexture(t->foes);
}

int title_update(title_scene *t, float dt)
{
    int ch, key;
    int play = 0;
    int typed_bad = 0;
    float before = t->time;

    title_animate(t, dt);
    if (t->shake > 0.0f)
        t->shake -= dt;
    if (t->message_time > 0.0f)
        t->message_time -= dt;

    /* Any key or click during the intro skips straight to the end of it. */
    if (t->time < INTRO_END) {
        if (GetKeyPressed() != 0 || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            t->time = INTRO_END;
        while (GetCharPressed() != 0) {}
        return 0;
    }

    if (t->credits.open) {
        credits_update(&t->credits, dt);
        return 0;
    }
    if (t->settings.open) {
        settings_update(&t->settings, dt);
        return 0;
    }

    /* The clock ticks as TICK and TOCK pulse (tick_tock_pulse). */
    if (floorf(t->time) != floorf(before))
        sfx_play((int)floorf(t->time) & 1 ? SFX_MENU_TOCK : SFX_MENU_TICK);

    if (ui_pressed(credits_button())) {
        credits_open(&t->credits);
        return 0;
    }
    if (ui_pressed(settings_button())) {
        settings_open(&t->settings);
        return 0;
    }

    while ((ch = GetCharPressed()) != 0) {
        if (!is_nick_char(ch))
            typed_bad = 1;
        else if (t->nick_len < TTT_MAX_NICK) {
            t->nick[t->nick_len++] = (char)ch;
            key_sound(1.0f);
        }
        else
            say(t, "16 characters max", 1);
    }
    if (typed_bad)
        say(t, "Letters, numbers, _ or -", 1);

    /* The key queue catches presses even when the key is released within
     * the same frame, which IsKeyPressed() can miss. */
    while ((key = GetKeyPressed()) != 0) {
        if (key == KEY_ENTER || key == KEY_KP_ENTER)
            play = 1;
        else if (key == KEY_BACKSPACE && t->nick_len > 0) {
            t->nick[--t->nick_len] = '\0';
            key_sound(0.8f);
        }
    }
    if (IsKeyPressedRepeat(KEY_BACKSPACE) && t->nick_len > 0) {
        t->nick[--t->nick_len] = '\0';
        key_sound(0.8f);
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), BUTTON))
        play = 1;

    if ((CheckCollisionPointRec(GetMousePosition(), BUTTON) && t->nick_len > 0) ||
        CheckCollisionPointRec(GetMousePosition(), credits_button()) ||
        CheckCollisionPointRec(GetMousePosition(), settings_button()))
        SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
    else if (CheckCollisionPointRec(GetMousePosition(), FIELD))
        SetMouseCursor(MOUSE_CURSOR_IBEAM);
    else
        SetMouseCursor(MOUSE_CURSOR_DEFAULT);

    if (play && t->nick_len == 0) {
        say(t, "Type a name first", 1);
        play = 0;
    }
    if (play) {
        SetMouseCursor(MOUSE_CURSOR_DEFAULT);
        sfx_play(SFX_BUTTON);
    }
    return play;
}

void title_draw(const title_scene *t)
{
    Vector2 shake = impact_shake(t->time);
    float ui = clamp01((t->time - UI_AT) / UI_FADE);

    backdrop_draw(t->time);

    /* Nudge on top of main.c's canvas scaling (BeginMode2D would replace it). */
    rlPushMatrix();
    rlTranslatef(shake.x, shake.y, 0.0f);
    draw_characters(t);
    draw_logo_word(t->foes, LOGO_FOES_Y, t->time, FOES_AT, 0.0f);
    draw_tock_smashed(t);
    draw_tick_sliced(t);
    rlPopMatrix();

    if (ui > 0.0f) {
        draw_panel(ui);
        draw_name_field(t, ui);
        draw_play_button(t, ui);
        if (!t->credits.open && !t->settings.open) {
            ui_button(settings_button(), "SETTINGS", ui_font(), 15.0f, NULL,
                      pieces_side_dark('O'), pieces_side_color('O'), ui);
            ui_button(credits_button(), "CREDITS", ui_font(), 15.0f, NULL, PLUM, CORAL, ui);
        }
    }
    credits_draw(&t->credits);
    settings_draw(&t->settings);
}
