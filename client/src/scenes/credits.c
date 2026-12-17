#include "scenes/credits.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "gfx/ui.h"
#include "rlgl.h"

/* One person, or one piece of music. section starts a new heading above
 * them; handle is the GitHub username (for music, the artist). section,
 * handle and detail are optional (NULL); detail can be several lines.
 * ASCII only: the small font has nothing else. */
typedef struct {
    const char *section, *name, *handle, *detail;
} credit;

/* The team first, then everything we used. First names are alphabetical in each section. */
static const credit LIST[] = {
    { "GAME DESIGN AND PROGRAMMING", "Jason S. Mahinay",        "awesomeFBK", "Game rules, rounds and clocks\n"
                                                                           "Game screen and rating system" },
    { "GAME FX, ART AND DESIGN",     "Jimmy Eleazar Mijares",   "mijimmi",    "Character art in Clip Studio Paint\n"
                                                                           "Pixel art in Aseprite\n"
                                                                           "Music and SFX selection" },
    { "SERVER & NETWORKING",         "Arnine Conejos",          "arninee",    "Player stats and win streaks\n"
                                                                           "Saving and loading records\n"
                                                                           "Rematches against the same foe" },
    { NULL,                          "Christian James Bayadog", "4Chronosx",  "Game server and matchmaking\n"
                                                                           "Message protocol and LAN discovery" },
    { NULL,                          "Kyle Lee",                "Leh0000",    "Running live matches on the server\n"
                                                                           "Ready check, turn clocks and results" },
    { NULL,                          "Warren Joseph Duterte",   "DripHard",   "Connecting the game to the server\n"
                                                                           "Finding servers on the network" },
    /* Every file and its link: assets/CREDITS.md. */
    { "FONTS",                       "Born2bSporty FS",         "Haley Wakamatsu", "UkiyoMoji Fonts, FontStruct" },
    { NULL,                          "monogram",                "Vinicius Menezio", "datagoblin.itch.io" },
    { NULL,                          "No Continue",             "Goma Shin",  "gomarice" },
    /* The music's terms ask for the links. */
    { "MUSIC AND SFX",               "Dragon Slayer",           "Makai Symphony", "makai-symphony.com" },
    { NULL,                          "New Challenger",          "HeatleyBros", "heatleybros.com, youtu.be/vlQaSqIvkFc" },
    { NULL,                          "Play It Cool",            "HeatleyBros", "heatleybros.com, youtu.be/wsrQogUxOIA" },
    { NULL,                          "Shamisen Samurai Rock",   "MOJI, MOMIZizm MUSiC", "music.storyinvention.com/en" },
    { NULL,                          "Sound Effects",           "Pixabay",    "54427377, Chisper, floraphonic\n"
                                                                           "freesound_community, juniorsoundays\n"
                                                                           "MatthewVakaliuk73627, skyscraper_seven\n"
                                                                           "SoundReality, SoundShelfStudio\n"
                                                                           "TommasoMotteran, u_lao9czi52e\n"
                                                                           "Universfield, Yodguard" },
};
#define LIST_N ((int)(sizeof LIST / sizeof LIST[0]))

/* ---- Layout (canvas px) ---- */
#define COL_W       528.0f
#define TITLE_Y     30.0f
#define LIST_TOP    102.0f   /* the list shows between these two... */
#define LIST_BOTTOM 630.0f
#define EDGE        48.0f    /* ...fading in and out over this much */
#define BACK_Y      651.0f
#define BACK_W      150.0f
#define BACK_H      42.0f
#define SMALL       15.0f

#define HEADING_H   51.0f    /* a heading and the space under it */
#define NAME_H      42.0f
#define LINE_H      24.0f    /* each small line under a name */
#define PERSON_GAP  30.0f
#define SECTION_GAP 36.0f    /* on top of PERSON_GAP */

/* ---- Rolling ---- */
#define ROLL_AFTER  2.5f     /* seconds to read the top before it moves */
#define ROLL_SPEED  34.0f
#define WHEEL_STEP  72.0f
#define KEY_SPEED   420.0f

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

static Rectangle column(void)
{
    Rectangle v = backdrop_view();
    return (Rectangle){ (SCREEN_W - COL_W) / 2.0f, v.y, COL_W, v.height };
}

static Rectangle back_button(void)
{
    return ui_snap_rect((Rectangle){ (SCREEN_W - BACK_W) / 2.0f, BACK_Y, BACK_W, BACK_H });
}

static float person_height(const credit *p)
{
    const char *s = p->detail;
    float h = NAME_H + (p->handle ? LINE_H : 0.0f) + (s ? LINE_H : 0.0f);
    for (; s && *s; s++)
        if (*s == '\n')
            h += LINE_H;
    return h;
}

static float section_gap(int i) { return i && LIST[i].section ? SECTION_GAP : 0.0f; }

/* How far the list can scroll before its last line clears the bottom fade. */
static float max_scroll(void)
{
    float h = (float)(LIST_N - 1) * PERSON_GAP;
    int i;
    for (i = 0; i < LIST_N; i++)
        h += section_gap(i) + (LIST[i].section ? HEADING_H : 0.0f) + person_height(&LIST[i]);
    return fmaxf(0.0f, h - (LIST_BOTTOM - LIST_TOP - 2.0f * EDGE));
}

void credits_open(credits_roll *c)
{
    memset(c, 0, sizeof *c);
    c->open = 1;
    sfx_play(SFX_POPUP);
}

void credits_update(credits_roll *c, float dt)
{
    float wheel = GetMouseWheelMove();
    int keys = IsKeyDown(KEY_DOWN) - IsKeyDown(KEY_UP), key;

    c->time += dt;
    if (wheel != 0.0f || keys)
        c->manual = 1;
    c->target += (float)keys * KEY_SPEED * dt - wheel * WHEEL_STEP;
    if (!c->manual && c->time > ROLL_AFTER)
        c->target += ROLL_SPEED * dt;
    c->target = fmaxf(0.0f, fminf(c->target, max_scroll()));
    c->scroll += (c->target - c->scroll) * (1.0f - expf(-14.0f * dt));

    while (GetCharPressed() != 0) {}   /* nothing typed here reaches the name box */
    while ((key = GetKeyPressed()) != 0)
        if (key == KEY_ESCAPE || key == KEY_ENTER || key == KEY_KP_ENTER)
            c->open = 0;
    if (ui_pressed(back_button()) || (ui_clicked(backdrop_view()) && !CheckCollisionPointRec(GetMousePosition(), column())))
        c->open = 0;
    SetMouseCursor(c->open && CheckCollisionPointRec(GetMousePosition(), back_button()) ? MOUSE_CURSOR_POINTING_HAND
                                                                                       : MOUSE_CURSOR_DEFAULT);
}

/* Opacity of a line whose middle is at canvas height y: lines fade out
 * before they reach the title or the BACK button. */
static float edge_fade(float y)
{
    float k = clamp01(fminf(y - LIST_TOP, LIST_BOTTOM - y) / EDGE);
    return k * k * (3.0f - 2.0f * k);
}

/* A centered line of the list at y, a box size tall. */
static void line(const char *s, float y, float size, float scroll, Color c, float a)
{
    a *= edge_fade(y + size / 2.0f - scroll);
    if (a > 0.0f)
        ui_shadow_text(s, SCREEN_W / 2.0f, y, size, c, a);
}

/* A section heading between two rules that fade toward the edges. */
static void heading(const char *s, float y, float scroll, float a)
{
    float half = ui_measure_text(ui_font(), s, SMALL, SMALL / 10.0f).x / 2.0f + 15.0f, cx = SCREEN_W / 2.0f;
    int len = (int)(COL_W / 2.0f - 30.0f - half), ry = (int)ui_snap(y + SMALL / 2.0f);
    Color c = Fade(UI_CORAL, a * edge_fade(y + SMALL / 2.0f - scroll));

    DrawRectangleGradientH((int)(cx - half) - len, ry, len, (int)UI_PX, Fade(c, 0.0f), c);
    DrawRectangleGradientH((int)(cx + half), ry, len, (int)UI_PX, c, Fade(c, 0.0f));
    line(s, y, SMALL, scroll, UI_CORAL, a);
}

static void draw_list(float scroll, float a)
{
    float y = LIST_TOP + EDGE;
    int i;

    /* Moved as a whole, so it rolls smoothly instead of hopping along ui.c's pixel grid. */
    rlPushMatrix();
    rlTranslatef(0.0f, -scroll, 0.0f);
    for (i = 0; i < LIST_N; i++) {
        const credit *p = &LIST[i];
        float ly;

        y += section_gap(i);
        if (p->section) {
            heading(p->section, y, scroll, a);
            y += HEADING_H;
        }
        line(p->name, y, 30.0f, scroll, UI_CREAM, a);
        ly = y + NAME_H;
        if (p->handle) {
            line(p->handle, ly, SMALL, scroll, UI_GOLD, a);
            ly += LINE_H;
        }
        if (p->detail) {
            int n, k;
            const char **rows = TextSplit(p->detail, '\n', &n);
            for (k = 0; k < n; k++, ly += LINE_H)
                line(rows[k], ly, SMALL, scroll, UI_LAVENDER, a);
        }
        y += person_height(p) + PERSON_GAP;
    }
    rlPopMatrix();
}

static void draw_scrollbar(float scroll, float a)
{
    float max = max_scroll(), shown = LIST_BOTTOM - LIST_TOP - 2.0f * EDGE;
    Rectangle col = column(), bar = { col.x + col.width - 18.0f, LIST_TOP + EDGE, UI_PX, shown };
    float h = shown * shown / (shown + max);

    if (max <= 0.0f)
        return;
    DrawRectangleRec(bar, Fade(WHITE, 0.08f * a));
    DrawRectangleRec((Rectangle){ bar.x, bar.y + (shown - h) * scroll / max, bar.width, h }, Fade(UI_LAVENDER, 0.8f * a));
}

void credits_draw(const credits_roll *c)
{
    float a = clamp01(c->time / 0.25f), cx = SCREEN_W / 2.0f;
    Rectangle col = column();

    if (!c->open)
        return;
    DrawRectangleRec(backdrop_view(), Fade((Color){ 8, 4, 18, 255 }, 0.6f * a));
    DrawRectangleRec(col, Fade((Color){ 14, 10, 26, 255 }, 0.95f * a));
    DrawRectangleRec((Rectangle){ col.x - UI_PX, col.y, UI_PX, col.height }, Fade(UI_CORAL, 0.6f * a));
    DrawRectangleRec((Rectangle){ col.x + col.width, col.y, UI_PX, col.height }, Fade(UI_CORAL, 0.6f * a));

    draw_list(c->scroll, a);
    draw_scrollbar(c->scroll, a);
    ui_shadow_text("CREDITS", cx, TITLE_Y, 54.0f, UI_CREAM, a);
    ui_button(back_button(), "BACK", ui_font(), SMALL, NULL, UI_PLUM, UI_CORAL, a);
}
