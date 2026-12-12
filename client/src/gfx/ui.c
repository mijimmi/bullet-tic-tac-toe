#include "gfx/ui.h"

#include <math.h>
#include <string.h>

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

float ui_icon_width(const ui_icon *icon, float px)
{
    size_t w = 0;
    int y;
    for (y = 0; y < icon->height; y++)
        if (strlen(icon->rows[y]) > w)
            w = strlen(icon->rows[y]);
    return (float)w * px;
}

void ui_icon_draw(const ui_icon *icon, Vector2 pos, float px, float alpha)
{
    int x, y;
    pos.x = floorf(pos.x);
    pos.y = floorf(pos.y);
    for (y = 0; y < icon->height; y++)
        for (x = 0; icon->rows[y][x]; x++) {
            const char *k = strchr(icon->keys, icon->rows[y][x]);
            if (icon->rows[y][x] == '.' || icon->rows[y][x] == ' ' || !k)
                continue;
            DrawRectangleRec((Rectangle){ pos.x + (float)x * px, pos.y + (float)y * px, px, px },
                             fade(icon->palette[k - icon->keys], alpha));
        }
}

void ui_panel(Rectangle r, float alpha)
{
    DrawRectangleRec((Rectangle){ r.x - 6, r.y + 6, r.width, r.height }, fade((Color){ 0, 0, 0, 90 }, alpha));
    DrawRectangleRec(r, fade(UI_PANEL, alpha));
    DrawRectangleLinesEx(r, 2.0f, fade((Color){ 255, 255, 255, 30 }, alpha));
}

int ui_clicked(Rectangle r)
{
    return IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), r);
}

int ui_button(Rectangle r, const char *label, Font font, float size, const ui_icon *icon,
              Color top, Color bottom, float alpha)
{
    int hover = CheckCollisionPointRec(GetMousePosition(), r);
    int down = hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    float lift = down ? 0.0f : (hover ? 3.0f : 1.5f);   /* rises off its shadow */
    Rectangle b = { r.x + lift, r.y - lift, r.width, r.height };
    float spacing = size * 0.14f, gap = 12.0f, px = floorf(size / 10.0f);
    Vector2 m = MeasureTextEx(font, label, size, spacing);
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
        float ih = (float)icon->height * px;
        float iy = floorf(b.y + (b.height - ih) / 2.0f);
        /* The icon gets the same hard shadow as the label. */
        ui_icon_draw(&(ui_icon){ icon->rows, icon->height, icon->keys,
                                 (const Color[8]){ UI_INK, UI_INK, UI_INK, UI_INK, UI_INK, UI_INK, UI_INK, UI_INK } },
                     (Vector2){ x - 3, iy + 3 }, px, alpha);
        ui_icon_draw(icon, (Vector2){ x, iy }, px, alpha);
        x += iw + gap;
    }
    DrawTextEx(font, label, (Vector2){ x - 3, y + 3 }, size, spacing, fade(UI_INK, alpha));
    DrawTextEx(font, label, (Vector2){ x, y }, size, spacing, fade(UI_CREAM, alpha));

    return ui_clicked(r);
}

void ui_shadow_text(const char *s, float cx, float y, float size, Color c, float a)
{
    Font font = GetFontDefault();
    float spacing = size / 10.0f;
    float shadow = fmaxf(2.0f, floorf(size / 13.0f));
    Vector2 m = MeasureTextEx(font, s, size, spacing);
    float x = floorf(cx - m.x / 2.0f);
    DrawTextEx(font, s, (Vector2){ x - shadow, y + shadow }, size, spacing, fade(UI_INK, a));
    DrawTextEx(font, s, (Vector2){ x, y }, size, spacing, fade(c, a));
}

/* A chunky pixel tick, 7 x 6 icon pixels. */
static const char *const TICK_ROWS[] = {
    "......#",
    ".....##",
    "#...##.",
    "##.##..",
    ".###...",
    "..#....",
};

Rectangle ui_checkbox_rect(Rectangle box, const char *label, float size)
{
    Vector2 m = MeasureTextEx(GetFontDefault(), label, size, size / 10.0f);
    return (Rectangle){ box.x, box.y, box.width + 10.0f + m.x, box.height };
}

void ui_checkbox_draw(Rectangle box, const char *label, float size, int on, float a)
{
    Font font = GetFontDefault();
    float spacing = size / 10.0f;
    Rectangle hit = ui_checkbox_rect(box, label, size);
    int hover = CheckCollisionPointRec(GetMousePosition(), hit);
    float tx = box.x + box.width + 10.0f, ty = floorf(box.y + (box.height - size) / 2.0f);

    DrawRectangleRec((Rectangle){ box.x - 3, box.y + 3, box.width, box.height }, fade(UI_INK, a));
    DrawRectangleRec(box, fade(on ? UI_GOLD : (hover ? (Color){ 70, 56, 110, 255 } : (Color){ 44, 34, 74, 255 }), a));
    DrawRectangleLinesEx(box, 2.0f, fade(UI_INK, a));
    if (on) {
        float px = floorf(box.width / 9.0f);
        ui_icon tick = { TICK_ROWS, 6, "#", &UI_INK };
        ui_icon_draw(&tick, (Vector2){ box.x + (box.width - 7.0f * px) / 2.0f, box.y + (box.height - 6.0f * px) / 2.0f }, px, a);
    }
    DrawTextEx(font, label, (Vector2){ tx - 2, ty + 2 }, size, spacing, fade(UI_INK, a));
    DrawTextEx(font, label, (Vector2){ tx, ty }, size, spacing, fade(hover ? WHITE : UI_CREAM, a));
}
