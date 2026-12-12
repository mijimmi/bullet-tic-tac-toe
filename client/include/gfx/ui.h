/*
 * ui.h - shared look for menus: palette, pixel-art icons, buttons.
 */
#ifndef TTT_UI_H
#define TTT_UI_H

#include "raylib.h"

static const Color UI_INK      = { 30, 22, 38, 255 };    /* outlines + shadows, like the logo */
static const Color UI_CREAM    = { 255, 240, 226, 255 };
static const Color UI_CORAL    = { 236, 104, 104, 255 };
static const Color UI_PLUM     = { 122, 38, 92, 255 };
static const Color UI_LAVENDER = { 150, 140, 255, 255 };
static const Color UI_GOLD     = { 255, 200, 92, 255 };
static const Color UI_PANEL    = { 14, 10, 26, 205 };

/* A pixel-art icon drawn from text rows, one character per pixel:
 * '.' or ' ' is empty; any other character picks a color from palette
 * by its position in keys (e.g. keys "#o", palette {outline, fill}).
 * px = screen size of one icon pixel. */
typedef struct {
    const char *const *rows;
    int         height;
    const char *keys;
    const Color *palette;
} ui_icon;

void  ui_icon_draw(const ui_icon *icon, Vector2 pos, float px, float alpha);
float ui_icon_width(const ui_icon *icon, float px);

/* The standard menu panel: dark glass with a drop shadow and a faint rim. */
void ui_panel(Rectangle r, float alpha);

/* A chunky button in the Play button's style: drop shadow, two-tone
 * gradient, ink border, a light band, and a label in font with an ink
 * shadow. icon (optional) sits left of the label. Returns 1 the frame
 * it's clicked. */
/* 1 the frame the mouse is released over r (after pressing it anywhere). */
int ui_clicked(Rectangle r);

int ui_button(Rectangle r, const char *label, Font font, float size, const ui_icon *icon,
              Color top, Color bottom, float alpha);

/* Text in the default font centered on cx, with a hard ink shadow
 * down-left like the title's labels. */
void ui_shadow_text(const char *s, float cx, float y, float size, Color c, float alpha);

/* A tick box with label to its right; box is the square. */
void      ui_checkbox_draw(Rectangle box, const char *label, float size, int on, float alpha);
/* The clickable area: the box and its label (pass it to ui_clicked). */
Rectangle ui_checkbox_rect(Rectangle box, const char *label, float size);

#endif
