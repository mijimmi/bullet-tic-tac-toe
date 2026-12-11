/*
 * ttt_client - raylib GUI.
 *
 * Do NOT include net.h (or any socket header) here: it clashes with
 * raylib.h on Windows. Talk to the server only through net_client.h.
 *
 * Usage: ttt_client [--server HOST:PORT]   (skip discovery, e.g. on
 *                                           networks that block broadcast)
 */
#include "raylib.h"

#include "net/net_client.h"
#include "protocol.h"

#define SCREEN_W 640
#define SCREEN_H 720

/* One screen at a time. Each scene gets an update + draw function. */
typedef enum {
    SCENE_LOGIN,    /* type nickname, press Find Match  -> LOGIN, JOIN   */
    SCENE_QUEUE,    /* "finding opponent..."            <- 220 MATCH     */
    SCENE_GAME,     /* board + both clocks, click cells -> MOVE <cell>   */
    SCENE_RESULT    /* win/loss/draw + rating delta, auto back to QUEUE  */
} scene;

int main(int argc, char **argv)
{
    scene current = SCENE_LOGIN;
    net_client *net;

    (void)argc; (void)argv; /* TODO(client): parse --server */

    InitWindow(SCREEN_W, SCREEN_H, "Bullet Tic-Tac-Toe");
    SetTargetFPS(60);

    /* Assets are copied next to the executable by CMake. */
    ChangeDirectory(GetApplicationDirectory());

    net = net_client_create();

    while (!WindowShouldClose()) {
        net_message msg;

        /* 1. Network: drain everything that arrived this frame. */
        while (net && net_client_poll(net, &msg) == 1) {
            /* TODO(client): switch (msg.code) -> update state / scene */
        }

        /* 2. Update + 3. Draw the current scene. */
        BeginDrawing();
        ClearBackground(RAYWHITE);

        switch (current) {
        case SCENE_LOGIN:
            DrawText("Bullet Tic-Tac-Toe", 40, 40, 40, DARKGRAY);
            DrawText("Setup OK - scenes not implemented yet.", 40, 100, 20, GRAY);
            DrawText(TextFormat("Discovery UDP %d  |  Game TCP %d",
                                TTT_DISCOVERY_PORT, TTT_DEFAULT_TCP_PORT),
                     40, 130, 20, GRAY);
            break;
        case SCENE_QUEUE:
        case SCENE_GAME:
        case SCENE_RESULT:
            /* TODO(client) */
            break;
        }

        DrawFPS(SCREEN_W - 90, SCREEN_H - 30);
        EndDrawing();
    }

    net_client_destroy(net);
    CloseWindow();
    return 0;
}
