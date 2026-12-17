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

/* Icons are assets/sprites/icons/<name>.png, loaded the first time they're
 * drawn. px = canvas px per icon pixel. */
void  ui_icon_draw(const char *name, Vector2 pos, float px, float alpha);
/* The icon's shape in one flat color (for hard shadows). */
void  ui_icon_draw_flat(const char *name, Vector2 pos, float px, Color c, float alpha);
float ui_icon_width(const char *name, float px);
float ui_icon_height(const char *name, float px);
void  ui_icons_unload(void);

/* ---- The pixel grid ----
 * One game pixel is UI_PX canvas px. UI pixel art and text are drawn in
 * whole game pixels on a grid starting at the canvas corner, so no two
 * pixel sizes mix. */
#define UI_PX 3.0f
float     ui_snap(float v);              /* to the nearest grid line */
Rectangle ui_snap_rect(Rectangle r);

/* Fits text (a name) into max_w: returns size if it fits there, else the
 * small tier's 15 if it fits that, else 15 with the text shortened and
 * ending in '.', written to out (n bytes). *text is set to s or out. */
float ui_fit_text(const char *s, float max_w, float size, char *out, int n, const char **text);

/* ---- Cards ----
 * ui_card: a framed card with a colored header band band_h tall (diagonal
 * stripes drifting, a shine sweeping across now and then), a hard ink
 * shadow and pixel corner brackets in the accent color.
 * ui_tab: a small notched plate with a label, e.g. hanging off a card's edge.
 * ui_ribbon: a plate with forked tails, text in ink (for ratings). */
void ui_card(Rectangle r, Color accent, float band_h, float time, float alpha);
void ui_tab(Rectangle r, Color fill, const char *text, float size, Color text_color, float alpha);
void ui_ribbon(float cx, float y, float w, float h, Color fill, const char *text, float size, float alpha);
/* A dark inset well (for stats and scores) with an optional colored top strip. */
void ui_well(Rectangle r, Color strip, float alpha);

/* ---- Text ----
 * ui_font() is the game's font handle (Born2bSporty), ui_display_font()
 * the big headline one (No Continue); both load on first use and fall
 * back to raylib's built-in font if missing. ui_font_unload() at exit.
 * Draw and measure with ui_draw_text / ui_measure_text, drop-ins for
 * DrawTextEx / MeasureTextEx: with either of our fonts the size picks the
 * font (under 20: monogram; under 40: Born2bSporty; 40 up: No Continue; the
 * tiers are at the top of ui.c), the text is centered in a box `size` tall
 * at pos.y and its position snaps to the grid. */
Font    ui_font(void);
Font    ui_display_font(void);
void    ui_font_unload(void);
Vector2 ui_measure_text(Font f, const char *s, float size, float spacing);
void    ui_draw_text(Font f, const char *s, Vector2 pos, float size, float spacing, Color c);

/* The standard menu panel: dark glass with a drop shadow and a faint rim. */
void ui_panel(Rectangle r, float alpha);

/* 1 the frame the mouse is released over r (after pressing it anywhere). */
int ui_clicked(Rectangle r);
/* The same for a button that does something: it also makes the button sound. */
int ui_pressed(Rectangle r);

/* A button in the Play button's style: drop shadow, two-tone gradient, ink
 * border, a light band, and a label in font with an ink shadow. icon (a
 * name, or NULL) sits left of the label. Returns 1 the frame it's clicked. */
int ui_button(Rectangle r, const char *label, Font font, float size, const char *icon,
              Color top, Color bottom, float alpha);

/* Text centered on cx, with a hard ink shadow one game pixel down-left. */
void ui_shadow_text(const char *s, float cx, float y, float size, Color c, float alpha);

/* "", ".", "..", "..." twice a second, for things being waited on. */
const char *ui_dots(float time);

/* A tick box with label to its right; box is the square. */
void      ui_checkbox_draw(Rectangle box, const char *label, float size, int on, float alpha);
/* The clickable area: the box and its label (pass it to ui_clicked). */
Rectangle ui_checkbox_rect(Rectangle box, const char *label, float size);

#endif
