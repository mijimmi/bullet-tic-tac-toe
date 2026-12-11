/*
 * ttt_client - raylib GUI.
 *
 * Do NOT include net.h (or any socket header) here: it clashes with
 * raylib.h on Windows. Talk to the server only through net_client.h.
 *
 * Usage: ttt_client [--server HOST:PORT]   (skip discovery, e.g. on
 *                                           networks that block broadcast)
 */
#include <math.h>

#include "raylib.h"
#include "rlgl.h"

#include "gfx/backdrop.h"
#include "scenes/intro.h"
#include "gfx/lightning.h"
#include "net/net_client.h"
#include "protocol.h"
#include "scenes/title.h"

/* One screen at a time. Each scene gets an update + draw function. */
typedef enum {
    SCENE_INTRO,    /* X slash + O smash on black, then the title       */
    SCENE_LOGIN,    /* type nickname, press Play        -> LOGIN, JOIN   */
    SCENE_QUEUE,    /* "finding opponent..."            <- 220 MATCH     */
    SCENE_GAME,     /* board + both clocks, click cells -> MOVE <cell>   */
    SCENE_RESULT    /* win/loss/draw + rating delta, auto back to QUEUE  */
} scene;

/* "FINDING A FOE..." in raylib's pixel font, colored like the Play label
 * (cream with a hard ink shadow down-left), and the player's name under it. */
static void draw_queue(const title_scene *t, float time)
{
    static const Color INK = { 30, 22, 38, 255 }, CREAM = { 255, 240, 226, 255 };
    const float size = 40.0f, spacing = 4.0f;
    const char *dots = "..." + (3 - (int)(time * 2.0f) % 4); /* "", ".", "..", "..." */
    const char *title = TextFormat("FINDING A FOE%s", dots);
    Font font = GetFontDefault();
    /* Measured with all three dots so the words don't shift as dots come and go. */
    float w = MeasureTextEx(font, "FINDING A FOE...", size, spacing).x;
    float x = floorf((SCREEN_W - w) / 2.0f), y = 318.0f;
    Vector2 m;

    backdrop_draw(time);
    DrawTextEx(font, title, (Vector2){ x - 3.0f, y + 3.0f }, size, spacing, INK);
    DrawTextEx(font, title, (Vector2){ x, y }, size, spacing, CREAM);

    m = MeasureTextEx(font, t->nick, 30.0f, 3.0f);
    DrawTextEx(font, t->nick, (Vector2){ floorf((SCREEN_W - m.x) / 2.0f) - 2.0f, y + 76.0f }, 30.0f, 3.0f, INK);
    DrawTextEx(font, t->nick, (Vector2){ floorf((SCREEN_W - m.x) / 2.0f), y + 74.0f }, 30.0f, 3.0f, WHITE);
}

/* Scenes are laid out on a fixed SCREEN_W x SCREEN_H canvas. Each frame
 * this works out how big the canvas can be drawn in the current window
 * (keeping its shape, centered) and points the mouse at canvas
 * coordinates, so scene code never has to know the window size. */
typedef struct {
    float scale, x, y;   /* canvas -> window: window = canvas * scale + (x, y) */
} canvas_fit;

static canvas_fit fit_canvas(void)
{
    canvas_fit f;
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();

    f.scale = fminf(sw / SCREEN_W, sh / SCREEN_H);
    f.x = floorf((sw - SCREEN_W * f.scale) / 2.0f);
    f.y = floorf((sh - SCREEN_H * f.scale) / 2.0f);

    SetMouseOffset((int)-f.x, (int)-f.y);
    SetMouseScale(1.0f / f.scale, 1.0f / f.scale);
    /* The backdrop fills the margins too, so a wide or tall window has no bars. */
    backdrop_set_view((Rectangle){ -f.x / f.scale, -f.y / f.scale, sw / f.scale, sh / f.scale });
    return f;
}

int main(int argc, char **argv)
{
    scene current = SCENE_INTRO;
    net_client *net;
    title_scene title;
    float scene_time = 0.0f;
    int   playing_out = 0;     /* Play was pressed: the slash + smash runs over the title */
    float whiteout = 0.0f;     /* white flash fading out after the intro or a transition */

    (void)argc; (void)argv; /* TODO(client): parse --server */

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(SCREEN_W, SCREEN_H, "Tick Tock Foes");
    SetWindowMinSize(SCREEN_W / 2, SCREEN_H / 2);
    SetTargetFPS(60);
    SetExitKey(KEY_NULL); /* Esc should not quit while typing a name */

    /* Assets are copied next to the executable by CMake. */
    ChangeDirectory(GetApplicationDirectory());

    title_load(&title);
    lightning_init();
    intro_start(0);
    net = net_client_create();

    while (!WindowShouldClose()) {
        net_message msg;
        float dt = GetFrameTime();
        canvas_fit fit = fit_canvas();

        scene_time += dt;
        whiteout = fmaxf(0.0f, whiteout - dt / 0.4f);
        if (current != SCENE_INTRO)   /* the first strike should land on the title */
            lightning_update(dt);
        if (IsKeyPressed(KEY_F11))
            ToggleBorderlessWindowed();

        /* 1. Network: drain everything that arrived this frame. */
        while (net && net_client_poll(net, &msg) == 1) {
            /* TODO(client): switch (msg.code) -> update state / scene */
        }

        /* 2. Update the current scene. */
        switch (current) {
        case SCENE_INTRO:
            if (intro_update(dt)) {
                current = SCENE_LOGIN;
                whiteout = 1.0f;
            }
            break;
        case SCENE_LOGIN:
            if (playing_out) {
                /* The title keeps animating under the slash + smash. */
                title.time += dt;
                if (intro_update(dt)) {
                    playing_out = 0;
                    current = SCENE_QUEUE;
                    scene_time = 0.0f;
                    whiteout = 1.0f;
                }
            } else if (title_update(&title, dt)) {
                /* TODO(networking): these only go out once net_client
                 * connects (discovery + connect happen before this). */
                if (net) {
                    net_client_send(net, TextFormat("LOGIN %s", title.nick));
                    net_client_send(net, "JOIN");
                }
                intro_start(1);
                playing_out = 1;
            }
            break;
        case SCENE_QUEUE:
        case SCENE_GAME:
        case SCENE_RESULT:
            /* TODO(client) */
            break;
        }

        /* 3. Draw it. */
        BeginDrawing();
        /* Effect layers have their own texture passes, before the canvas transform. */
        if (current == SCENE_INTRO || playing_out)
            intro_prerender();
        else
            lightning_prerender();
        ClearBackground(BLACK);
        rlPushMatrix();
        rlTranslatef(fit.x, fit.y, 0.0f);
        rlScalef(fit.scale, fit.scale, 1.0f);

        switch (current) {
        case SCENE_INTRO:
            intro_draw();
            break;
        case SCENE_LOGIN:
            title_draw(&title);
            if (playing_out)
                intro_draw();
            break;
        case SCENE_QUEUE:
            draw_queue(&title, scene_time);
            break;
        case SCENE_GAME:
        case SCENE_RESULT:
            /* TODO(client) */
            break;
        }

        if (whiteout > 0.0f)
            DrawRectangleRec(backdrop_view(), Fade(WHITE, whiteout));

        rlPopMatrix();
        EndDrawing();
    }

    intro_unload();
    lightning_unload();
    title_unload(&title);
    net_client_destroy(net);
    CloseWindow();
    return 0;
}
