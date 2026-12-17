/*
 * ttt_client - raylib GUI.
 *
 * Do NOT include net.h (or any socket header) here: it clashes with
 * raylib.h on Windows. Talk to the server only through net_client.h.
 *
 * Usage: ttt_client [--server IPV4[:PORT]]   (skip discovery, e.g. on
 *                                             networks that block broadcast)
 *        ttt_client --local                local test mode: no server, you
 *                                           play both sides against "Rival"
 *                                           (see net/local_server.h)
 *
 * Keys: F11 borderless fullscreen, F2 color filter on/off, Esc leaves the
 * matchmaking queue or closes the credits or settings.
 *
 * Dev aids (environment variables):
 *   TTT_FILTER=0            start with the color filter off
 *   TTT_SNAPSHOT=1.5,4      save snapshot_1500ms.png etc. next to the exe
 *                           at those times (seconds since start), then quit
 *                           after the last one; for checking visuals
 *   TTT_AUTOPLAY=x|o        on the title, type "Tester" and press Play by
 *                           itself, with the X (or O) transition; with no
 *                           server, the queue screen shows made-up stats,
 *                           finds a made-up foe after 2.5 s and you get
 *                           X (or O); the foe readies up ~3.4 s in
 *   TTT_AUTOREADY=1         start with the AUTO-READY box ticked
 *   TTT_LOCAL_FOE=slow|leave|drop
 *                           with --local: the foe takes 3 s to accept a
 *                           rematch, leaves 3 s into the rematch choice, or
 *                           disconnects 3 s into each round (see
 *                           local_server_set_foe)
 *   TTT_DROP_AT=secs        pretend the connection drops at that time
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "raylib.h"
#include "rlgl.h"

#include "audio/music.h"
#include "audio/sfx.h"
#include "gfx/backdrop.h"
#include "scenes/intro.h"
#include "scenes/settings.h"
#include "scenes/game.h"
#include "scenes/match_found.h"
#include "gfx/pieces.h"
#include "gfx/lightning.h"
#include "gfx/post.h"
#include "gfx/ui.h"
#include "gfx/stats.h"
#include "net/local_server.h"
#include "net/net_client.h"
#include "net/profile.h"
#include "scenes/queue.h"
#include "protocol.h"
#include "scenes/alert.h"
#include "scenes/title.h"

/* One screen at a time. Each scene gets an update + draw function. */
typedef enum {
    SCENE_INTRO,    /* X slash + O smash on black, then the title       */
    SCENE_LOGIN,    /* type nickname, press Play        -> LOGIN, JOIN   */
    SCENE_QUEUE,    /* "finding opponent..."            <- 220 MATCH     */
    SCENE_MATCH,    /* both players, coin flip for X/O  -> READY         */
    SCENE_GAME,     /* board + both clocks, click cells -> MOVE <cell>   */
                    /* then REMATCH (-> 220 MATCH: ROUND N) or LEAVE     */
    SCENE_RESULT    /* unused: the round's result shows on the board     */
} scene;

/* Opens the window bigger than the canvas: most of the screen's height,
 * a bit wider than the canvas's shape so the characters get room at the
 * sides, centered. */
static void size_window(void)
{
    int mon = GetCurrentMonitor();
    int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
    int h, w;

    if (mw <= 0 || mh <= 0)
        return;
    h = (int)(mh * 0.82f);
    w = (int)(h * 1.25f * SCREEN_W / SCREEN_H);
    if (w > (int)(mw * 0.9f))
        w = (int)(mw * 0.9f);
    if (h < SCREEN_H || w < SCREEN_W)
        return;   /* small screen: keep the canvas's own size */
    SetWindowSize(w, h);
    SetWindowPosition(GetMonitorPosition(mon).x + (mw - w) / 2,
                      (int)GetMonitorPosition(mon).y + (mh - h) / 2);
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

/* Where the client's lines go: the local test referee with --local,
 * otherwise the server. Both answer through the same polling below. */
static void send_line(net_client *net, local_server *local, const char *line)
{
    if (local)
        local_server_send(local, line, (long long)(GetTime() * 1000.0));
    else if (net)
        net_client_send(net, line);
}

/* The XO in the title bar and taskbar; the system picks the size it needs. */
static void set_window_icon(void)
{
#ifndef __APPLE__   /* windows have no icons there */
    static const int SIZES[] = { 16, 24, 32, 48 };
    Image icons[4];
    int i, n = 0;
    for (i = 0; i < 4; i++) {
        icons[n] = LoadImage(TextFormat("assets/ui/icon_%d.png", SIZES[i]));
        if (IsImageValid(icons[n]))
            n++;
    }
    if (n > 0)
        SetWindowIcons(icons, n);
    while (n > 0)
        UnloadImage(icons[--n]);
#endif
}

/* How long finding the server by broadcast may take before we give up. */
#define DISCOVER_TIMEOUT_MS 5000

/* Queues LOGIN (if not already logged in) and JOIN, then starts the Play
 * transition animation over the title. */
static void begin_play(net_client *net, local_server *local, player_profile *profile,
                       const char *nick, char *logged_in_as, int *login_pending,
                       const char *autoplay, int *playing_out)
{
    if (!logged_in_as[0]) {
        profile_reset(profile, nick);
        send_line(net, local, TextFormat("LOGIN %s", nick));
        strcpy(logged_in_as, nick);
        *login_pending = 1;
    }
    send_line(net, local, "JOIN");
    if (autoplay && !local && !profile->known && !(net && net_client_is_connected(net))) {
        /* No server to ask: pretend it said hello, to see the stats. */
        net_message fake = { TTT_OK_WELCOME, "" };
        snprintf(fake.text, sizeof fake.text, "WELCOME %s 1000 12 5 1 3 4", profile->nick);
        profile_apply(profile, &fake);
    }
    /* Half the show each time: the X or the O, at random. */
    if (autoplay)
        intro_start(autoplay[0] == 'o' ? INTRO_O : INTRO_X);
    else
        intro_start(GetRandomValue(0, 1) ? INTRO_X : INTRO_O);
    *playing_out = 1;
}

int main(int argc, char **argv)
{
    scene current = SCENE_INTRO;
    net_client *net;
    local_server *local = NULL;   /* --local: no server, the referee runs in here */
    game_scene game;
    title_scene title;
    player_profile profile;
    player_profile foe;        /* the opponent on the match-found screen */
    match_found mf;
    int   auto_ready = 0;      /* the AUTO-READY box; kept between matches */
    char  logged_in_as[TTT_MAX_NICK + 1] = "";   /* the nick we sent LOGIN with, if any */
    int   login_pending = 0;   /* that LOGIN hasn't been answered yet */
    float scene_time = 0.0f;
    int   playing_out = 0;     /* Play was pressed: the slash + smash runs over the title */
    float whiteout = 0.0f;     /* white flash fading out after the intro or a transition */
    float run_time = 0.0f;
    float snaps[16];
    int   snap_n = 0, snap_i = 0;
    const char *snap_env = getenv("TTT_SNAPSHOT");
    const char *filter_env = getenv("TTT_FILTER");
    const char *autoplay = getenv("TTT_AUTOPLAY");
    const char *autoready_env = getenv("TTT_AUTOREADY");
    const char *local_foe_env = getenv("TTT_LOCAL_FOE");
    float drop_at = getenv("TTT_DROP_AT") ? (float)atof(getenv("TTT_DROP_AT")) : 0.0f;
    alert_scene alert;            /* "disconnected" / "left", over the scene */
    net_message held;             /* a MATCH that came while the alert was just up */
    int has_held = 0;
    char server_host[64] = "";   /* --server IPV4[:PORT]; empty = find it by broadcast */
    int  server_port = TTT_DEFAULT_TCP_PORT;
    int  net_started = 0;        /* net_client_connect() ran for this net_client */
    int  ever_connected = 0;     /* TCP connect finished at least once on this net_client */
    int  discovering = 0;        /* non-blocking UDP discovery is in progress */
    local_foe foe_mode = LOCAL_FOE_INSTANT;

    if (snap_env) {
        const char *p = snap_env;
        while (*p && snap_n < 16) {
            snaps[snap_n++] = (float)strtod(p, (char **)&p);
            while (*p == ',' || *p == ' ')
                p++;
        }
    }

    {
        int i;
        for (i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--local") == 0)
                local = local_server_create((unsigned)time(NULL));
            if (strcmp(argv[i], "--export-sprites") == 0 && i + 1 < argc) {
                int ok = pieces_export(argv[i + 1]) && ui_export_icons(argv[i + 1]) &&
                         stats_export_icons(argv[i + 1]) && queue_export_icons(argv[i + 1]) &&
                         game_export_icons(argv[i + 1]) && alert_export_icons(argv[i + 1]);
                printf("%s sprites to %s\n", ok ? "wrote" : "couldn't write", argv[i + 1]);
                return ok ? 0 : 1;
            }
            if (strcmp(argv[i], "--server") == 0) {
                const char *arg, *colon;
                size_t hl;
                long p = TTT_DEFAULT_TCP_PORT;

                if (i + 1 >= argc) {
                    fprintf(stderr, "usage: ttt_client [--server IPV4[:PORT]]\n");
                    return 1;
                }
                arg = argv[++i];
                colon = strrchr(arg, ':');
                hl = colon ? (size_t)(colon - arg) : strlen(arg);
                if (colon) {
                    char *end = NULL;
                    p = strtol(colon + 1, &end, 10);
                    if (end == colon + 1 || *end != '\0')
                        p = 0;
                }
                if (hl == 0 || hl >= sizeof server_host || p < 1 || p > 65535) {
                    fprintf(stderr, "usage: ttt_client [--server IPV4[:PORT]]\n");
                    return 1;
                }
                memcpy(server_host, arg, hl);
                server_host[hl] = '\0';
                if (!net_client_host_is_valid(server_host)) {
                    fprintf(stderr, "usage: ttt_client [--server IPV4[:PORT]]\n");
                    return 1;
                }
                server_port = (int)p;
            }
        }
    }

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(SCREEN_W, SCREEN_H, "Tick Tock Foes");
    SetWindowMinSize(SCREEN_W / 2, SCREEN_H / 2);
    size_window();
    SetTargetFPS(60);
    SetExitKey(KEY_NULL); /* Esc should not quit while typing a name */

    /* Assets are copied next to the executable by CMake. */
    ChangeDirectory(GetApplicationDirectory());

    set_window_icon();
    sfx_load();
    settings_load();
    title_load(&title);
    pieces_load();
    lightning_init();
    post_init();
    if (filter_env && filter_env[0] == '0')
        post_toggle();
    intro_start(INTRO_FULL);
    net = local ? NULL : net_client_create();
    profile_reset(&profile, "");
    profile_reset(&foe, "");
    memset(&mf, 0, sizeof mf);
    memset(&game, 0, sizeof game);
    memset(&alert, 0, sizeof alert);
    if (local_foe_env)
        foe_mode = strcmp(local_foe_env, "slow") == 0    ? LOCAL_FOE_SLOW
                   : strcmp(local_foe_env, "leave") == 0 ? LOCAL_FOE_LEAVES
                   : strcmp(local_foe_env, "drop") == 0  ? LOCAL_FOE_DROPS
                                                         : LOCAL_FOE_INSTANT;
    local_server_set_foe(local, foe_mode);
    if (autoready_env && autoready_env[0] == '1')
        auto_ready = 1;

    while (!WindowShouldClose()) {
        net_message msg;
        float dt = GetFrameTime();
        canvas_fit fit = fit_canvas();

        scene_time += dt;
        run_time += dt;
        whiteout = fmaxf(0.0f, whiteout - dt / 0.4f);
        if (current != SCENE_INTRO)   /* the first strike should land on the title */
            lightning_update(dt);
        if (IsKeyPressed(KEY_F11))
            ToggleBorderlessWindowed();
        if (IsKeyPressed(KEY_F2))
            post_toggle();

        /* 1. Network: drain everything that arrived this frame. With no
         * server, TTT_AUTOPLAY makes up the messages a match would bring. */
        {
            net_message fake[3];
            int fake_n = 0, fake_i = 0, dropped = 0;

            if (autoplay && !local && !(net && net_client_is_connected(net))) {
                if (current == SCENE_QUEUE && scene_time >= 2.5f && scene_time - dt < 2.5f) {
                    fake[0].code = TTT_EV_MATCH;
                    snprintf(fake[0].text, sizeof fake[0].text, "MATCH %c Rival 1040 %d", autoplay[0] == 'o' ? 'O' : 'X', TTT_CLOCK_MS);
                    fake[1].code = TTT_OK_STATS;
                    snprintf(fake[1].text, sizeof fake[1].text, "STATS Rival 1040 9 7 2 3 5");
                    fake_n = 2;
                } else if (current == SCENE_MATCH && !mf.foe_ready && mf.time >= 3.4f) {
                    fake[0].code = TTT_EV_OPP_READY;
                    snprintf(fake[0].text, sizeof fake[0].text, "OPP_READY");
                    fake_n = 1;
                } else if (current == SCENE_MATCH && mf.time >= TTT_READY_MS / 1000.0f && !(mf.you_ready && mf.foe_ready)) {
                    /* What the server does when time runs out. */
                    fake[0].code = mf.you_ready ? TTT_OK_QUEUED : TTT_OK_LEFT_QUEUE;
                    snprintf(fake[0].text, sizeof fake[0].text, mf.you_ready ? "QUEUED" : "LEFT_QUEUE");
                    fake_n = 1;
                }
            }

            /* A new match that arrived as the alert went up, once it's been read. */
            if (has_held && (alert.kind == ALERT_NONE || alert.time >= 2.0f)) {
                fake[fake_n++] = held;
                has_held = 0;
            }
            if (drop_at > 0.0f && run_time >= drop_at) {   /* TTT_DROP_AT */
                drop_at = 0.0f;
                dropped = 1;
                ever_connected = 1;   /* a lost connection, even with no server */
            }

            for (;;) {
                if (fake_i < fake_n) {
                    msg = fake[fake_i++];
                } else if (local) {
                    if (dropped || local_server_poll(local, &msg, (long long)(GetTime() * 1000.0)) != 1)
                        break;
                } else {
                    int got = net ? net_client_poll(net, &msg) : 0;
                    if (net && net_client_is_connected(net))
                        ever_connected = 1;
                    if (got == -1)
                        dropped = 1;
                    if (got != 1)
                        break;
                }
                profile_apply(&profile, &msg);   /* WELCOME, STATS, RESULT carry our numbers */

                switch (msg.code) {
                case TTT_OK_WELCOME:
                    login_pending = 0;
                    break;
                case TTT_ERR_NICK_TAKEN:
                case TTT_ERR_BAD_NICK:
                    /* 410 also answers STATS about a foe who's gone: that says
                     * nothing about our own name. */
                    if (!login_pending)
                        break;
                    login_pending = 0;
                    logged_in_as[0] = '\0';
                    playing_out = 0;
                    has_held = 0;
                    current = SCENE_LOGIN;
                    title.message = msg.code == TTT_ERR_NICK_TAKEN ? "NAME ALREADY TAKEN"
                                                                   : "INVALID NICKNAME";
                    title.message_time = 3.0f;
                    title.shake = 0.35f;
                    break;
                case TTT_ERR_NOT_LOGGED_IN:
                    logged_in_as[0] = '\0';
                    if (current == SCENE_QUEUE || (current == SCENE_LOGIN && playing_out)) {
                        playing_out = 0;
                        has_held = 0;
                        current = SCENE_LOGIN;
                    }
                    break;
                case TTT_EV_MATCH:
                    /* A foe was already waiting, so the pairing came under the
                     * Play animation, before the queue screen is up: keep it
                     * until we get there. */
                    if (current == SCENE_LOGIN && playing_out) {
                        held = msg;
                        has_held = 1;
                        break;
                    }
                    /* LEAVE from the queue crossed a 220 MATCH in flight: the
                     * server thinks we're MATCHED while we're back on the title.
                     * Drop and recreate the socket so the foe is re-queued and
                     * our next Play starts cleanly. */
                    if (current == SCENE_LOGIN && !playing_out && !local) {
                        net_client_destroy(net);
                        net = net_client_create();
                        net_started = 0;
                        ever_connected = 0;
                        logged_in_as[0] = '\0';
                        has_held = 0;
                        break;
                    }
                    /* Just after a foe left: let the alert be read first. */
                    if (alert.kind != ALERT_NONE && alert.kind != ALERT_YOU_DROPPED &&
                        alert.kind != ALERT_NO_SERVER && alert.time < 2.0f) {
                        held = msg;
                        has_held = 1;
                        break;
                    }
                    /* From the queue: a new match. From the board: a rematch (ROUND N). */
                    if ((current == SCENE_QUEUE || current == SCENE_GAME ||
                         (alert.kind != ALERT_NONE && alert.kind != ALERT_YOU_DROPPED &&
                          alert.kind != ALERT_NO_SERVER)) &&
                        match_found_start(&mf, msg.text)) {
                        alert.kind = ALERT_NONE;
                        if (strcmp(foe.nick, mf.foe_nick) != 0)
                            profile_reset(&foe, mf.foe_nick);
                        foe.rating = mf.foe_rating;
                        send_line(net, local, TextFormat("STATS %s", mf.foe_nick));
                        current = SCENE_MATCH;
                        scene_time = 0.0f;
                        whiteout = 0.7f;
                    }
                    break;
                case TTT_OK_STATS:
                    if (foe.nick[0])
                        profile_apply(&foe, &msg);   /* only takes it if it's about them */
                    break;
                case TTT_EV_OPP_READY:
                    if (current == SCENE_MATCH)
                        match_found_foe_ready(&mf);
                    break;
                case TTT_EV_BOARD:
                    /* Both were ready: the round is on. */
                    if (current == SCENE_MATCH) {
                        game_begin(&game, mf.side, mf.round, local != NULL);
                        current = SCENE_GAME;
                        scene_time = 0.0f;
                    }
                    if (current == SCENE_GAME)
                        game_on_message(&game, &msg);
                    break;
                case TTT_EV_RESULT:
                    if (current == SCENE_GAME) {
                        game_on_message(&game, &msg);
                        /* Our numbers come in the RESULT; ask for the foe's new ones. */
                        send_line(net, local, TextFormat("STATS %s", foe.nick));
                    }
                    break;
                case TTT_EV_SET:
                case TTT_EV_OPP_REMATCH:
                    if (current == SCENE_GAME)
                        game_on_message(&game, &msg);
                    break;
                case TTT_OK_QUEUED:
                    has_held = 0;
                    /* The foe didn't ready up, the match ended, or someone left
                     * it: back in line. If it was the foe's doing, say so. */
                    if (alert.kind != ALERT_NONE)
                        break;
                    if (current == SCENE_GAME && game.chose != GAME_LEAVE) {
                        float since = game.over ? game.time - game.over_time : 0.0f;
                        int timed_out = since >= (TTT_ROUND_END_MS + TTT_REMATCH_MS) / 1000.0f - 0.3f;
                        alert_kind k = ALERT_NONE;
                        if (game.over && strcmp(game.reason, "FORFEIT") == 0 && game.winner == game.you_side)
                            k = ALERT_FOE_DROPPED;   /* mid-round: they dropped */
                        else if (game.over && !game.set_over && !timed_out)
                            k = ALERT_FOE_LEFT;      /* FIND NEW FOE, or a drop, during the choice */
                        else if (game.over && !game.set_over && game.chose == GAME_REMATCH)
                            k = ALERT_FOE_DECLINED;  /* you asked, they let it run out */
                        if (k != ALERT_NONE) {
                            alert_open(&alert, k, foe.nick);
                            alert_set_score(&alert, game.wins, game.losses, game.draws);
                            break;
                        }
                    }
                    if (current == SCENE_MATCH && mf.you_ready && !mf.foe_ready) {
                        alert_open(&alert, ALERT_FOE_NO_SHOW, mf.foe_nick);
                        break;
                    }
                    if (current == SCENE_MATCH || current == SCENE_GAME) {
                        if (current == SCENE_GAME)
                            whiteout = 0.6f;
                        current = SCENE_QUEUE;
                        scene_time = 0.0f;
                    }
                    break;
                case TTT_OK_LEFT_QUEUE:
                    has_held = 0;
                    /* We didn't ready up, or didn't pick REMATCH, in time. */
                    if (current == SCENE_MATCH || current == SCENE_GAME) {
                        current = SCENE_LOGIN;
                        whiteout = 0.6f;
                    }
                    /* Both picked FIND NEW FOE at once: the foe's LEAVE had
                     * already put us back in line, so ours took us out of it.
                     * Cancelling goes straight to the title, so on the queue
                     * screen we still want a foe: get back in line. */
                    else if (current == SCENE_QUEUE)
                        send_line(net, local, "JOIN");
                    break;
                default:
                    /* TODO(client): the rest -> update state / scene */
                    break;
                }
            }

            /* We lost the server (or never managed to connect). Out there it
             * counts as leaving (a forfeit mid-round); here, say so and start
             * over from the title. */
            if (dropped) {
                /* playing_out: Play was pressed and the connect failed under the intro. */
                if (current == SCENE_QUEUE || current == SCENE_MATCH || current == SCENE_GAME ||
                    (current == SCENE_LOGIN && playing_out)) {
                    alert_open(&alert, (local || ever_connected) ? ALERT_YOU_DROPPED : ALERT_NO_SERVER,
                               NULL);
                    alert.mid_round = current == SCENE_GAME && !game.over;
                    alert.by_address = server_host[0] != '\0';
                }
                playing_out = 0;
                discovering = 0;
                if (local) {   /* a fresh referee, like a fresh connection */
                    local_server_destroy(local);
                    local = local_server_create((unsigned)time(NULL));
                    local_server_set_foe(local, foe_mode);
                } else {
                    net_client_destroy(net);
                    net = net_client_create();
                    net_started = 0;   /* the next Play connects again */
                    ever_connected = 0;
                }
                logged_in_as[0] = '\0';
                has_held = 0;
            }
        }

        /* 2. Update the current scene, or the alert over it. */
        if (alert.kind != ALERT_NONE) {
            alert_action act = alert_update(&alert, dt);
            if (act == ALERT_FIND_FOE) {   /* the server queued us already */
                alert.kind = ALERT_NONE;
                current = SCENE_QUEUE;
                scene_time = 0.0f;
                whiteout = 0.6f;
            } else if (act == ALERT_TITLE) {
                if (has_held && !local) {
                    /* Already paired again, so the server would refuse LEAVE:
                     * drop the connection instead, which re-queues the foe. */
                    net_client_destroy(net);
                    net = net_client_create();
                    net_started = 0;
                    ever_connected = 0;
                    logged_in_as[0] = '\0';
                } else if (alert.kind != ALERT_YOU_DROPPED && alert.kind != ALERT_NO_SERVER) {
                    send_line(net, local, "LEAVE");   /* out of the queue */
                }
                alert.kind = ALERT_NONE;
                has_held = 0;
                playing_out = 0;
                discovering = 0;
                current = SCENE_LOGIN;
                whiteout = 0.6f;
            }
        } else
        switch (current) {
        case SCENE_INTRO:
            if (intro_update(dt)) {
                current = SCENE_LOGIN;
                whiteout = 1.0f;
            }
            break;
        case SCENE_LOGIN:
            if (discovering) {
                char found[64];
                int found_port = 0, r;

                title_animate(&title, dt);
                title.message = "SEARCHING FOR SERVER...";
                title.message_time = 0.5f;
                if (IsKeyPressed(KEY_ESCAPE)) {
                    net_client_discover_cancel(net);
                    discovering = 0;
                    title.message_time = 0.0f;
                    break;
                }
                r = net_client_discover_poll(net, found, sizeof found, &found_port);
                if (r < 0) {
                    discovering = 0;
                    title.message_time = 0.0f;
                    alert_open(&alert, ALERT_NO_SERVER, NULL);
                } else if (r > 0) {
                    discovering = 0;
                    title.message_time = 0.0f;
                    if (net_client_connect(net, found, found_port) != 0) {
                        alert_open(&alert, ALERT_NO_SERVER, NULL);
                    } else {
                        net_started = 1;
                        ever_connected = net_client_is_connected(net);
                        begin_play(net, local, &profile, title.nick, logged_in_as, &login_pending,
                                   autoplay, &playing_out);
                    }
                }
            } else if (playing_out) {
                /* The title keeps animating under the slash + smash. */
                title_animate(&title, dt);
                if (intro_update(dt)) {
                    playing_out = 0;
                    current = SCENE_QUEUE;
                    scene_time = 0.0f;
                    whiteout = 1.0f;
                }
            } else if (title_update(&title, dt) ||
                       (autoplay && title.time > 2.0f && title.nick_len == 0)) {
                if (title.nick_len == 0) {   /* TTT_AUTOPLAY */
                    strcpy(title.nick, "Tester");
                    title.nick_len = (int)strlen(title.nick);
                }
                /* Back from the queue with a different name: the server takes
                 * LOGIN only once per connection, so close it (the server
                 * sees the disconnect) and start a fresh one for the new name.
                 * Same name: just JOIN again. */
                if (logged_in_as[0] && strcmp(logged_in_as, title.nick) != 0) {
                    if (!local) {   /* the local referee takes a new LOGIN from the lobby */
                        net_client_destroy(net);
                        net = net_client_create();
                        net_started = 0;
                        ever_connected = 0;
                    }
                    logged_in_as[0] = '\0';
                }
                /* First Play, or after a drop / name change: connect to --server
                 * or start non-blocking discovery. Autoplay without --server
                 * runs its offline demo without touching the network. */
                if (!local && !net_started && !(autoplay && !server_host[0])) {
                    if (server_host[0]) {
                        if (net_client_connect(net, server_host, server_port) != 0) {
                            alert_open(&alert, ALERT_NO_SERVER, NULL);
                            alert.by_address = 1;
                            break;
                        }
                        net_started = 1;
                        ever_connected = net_client_is_connected(net);
                    } else {
                        if (net_client_discover_start(net, DISCOVER_TIMEOUT_MS) != 0) {
                            alert_open(&alert, ALERT_NO_SERVER, NULL);
                            break;
                        }
                        discovering = 1;
                        title.message = "SEARCHING FOR SERVER...";
                        title.message_time = 0.5f;
                        break;
                    }
                }
                begin_play(net, local, &profile, title.nick, logged_in_as, &login_pending, autoplay,
                           &playing_out);
            }
            break;
        case SCENE_QUEUE:
            if (queue_update()) {
                send_line(net, local, "LEAVE");
                current = SCENE_LOGIN;
                whiteout = 0.6f;
            }
            break;
        case SCENE_MATCH:
            if (match_found_update(&mf, dt, &auto_ready))
                send_line(net, local, "READY");
            break;
        case SCENE_GAME: {
            int cell = -1;
            match_found_animate(&mf, dt);   /* lets the backdrop push finish */
            switch (game_update(&game, dt, &cell)) {
            case GAME_MOVE:
                send_line(net, local, TextFormat("MOVE %d", cell));
                break;
            case GAME_REMATCH:
                send_line(net, local, "REMATCH");
                break;
            case GAME_LEAVE:
                send_line(net, local, "LEAVE");
                break;
            default:
                break;
            }
            break;
        }
        case SCENE_RESULT:
            /* TODO(client) */
            break;
        }

        /* The menu's music comes in once the logo has landed, muffled behind
         * the credits. The match's starts with the first board and plays on
         * through the rematches. Silence for the first match-found screen,
         * and while an alert is up. */
        {
            music_kind want = MUSIC_NONE;
            if (alert.kind != ALERT_NONE)
                want = MUSIC_NONE;
            else if (current == SCENE_QUEUE || (current == SCENE_LOGIN && playing_out))
                want = MUSIC_QUEUE;
            else if (current == SCENE_LOGIN && title.time >= 1.0f)
                want = MUSIC_MENU;
            else if (current == SCENE_GAME || (current == SCENE_MATCH && mf.round > 1))
                want = MUSIC_MATCH;
            music_update(want, title.credits.open, dt);
        }

        /* Your side owns the backdrop from the coin flip into the game. */
        {
            /* Your side's color takes the backdrop on the match-found screen and
             * keeps it through the game. Readied before it got all the way
             * across? It finishes sweeping over as the board comes up. */
            float take = current == SCENE_MATCH || current == SCENE_GAME ? match_found_takeover(&mf) : 0.0f;
            if (current == SCENE_GAME) {
                float k = fminf(1.0f, game.time / 0.35f), sweep = k * k * (3.0f - 2.0f * k);
                float sign = mf.side == 'O' ? 1.0f : -1.0f;
                if (fabsf(take) < sweep)
                    take = sign * sweep;
            }
            backdrop_set_takeover(take);
        }
        /* No giant X / O or clock behind the queue, match-found and board screens. */
        backdrop_set_emblems(current != SCENE_QUEUE && current != SCENE_MATCH && current != SCENE_GAME);
        backdrop_set_clock(current != SCENE_QUEUE && current != SCENE_MATCH && current != SCENE_GAME);

        /* 3. Draw it. */
        BeginDrawing();
        /* Effect layers have their own texture passes, before the canvas transform. */
        if (current == SCENE_INTRO || playing_out)
            intro_prerender();
        else
            lightning_prerender();
        if (current == SCENE_GAME)
            game_prerender(&game);
        post_begin();            /* the frame goes to the color filter, not straight to the screen */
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
            queue_draw(&profile, scene_time);
            break;
        case SCENE_MATCH:
            match_found_draw(&mf, &profile, &foe, auto_ready);
            break;
        case SCENE_GAME:
            game.hide_panel = alert.kind != ALERT_NONE;
            game_draw(&game, &profile, &foe);
            break;
        case SCENE_RESULT:
            /* TODO(client) */
            break;
        }
        alert_draw(&alert);

        if (whiteout > 0.0f)
            DrawRectangleRec(backdrop_view(), Fade(WHITE, whiteout));

        rlPopMatrix();
        post_set_gray(current == SCENE_GAME ? game_gray(&game) : 0.0f);
        post_end(fit.scale);

        if (snap_i < snap_n && run_time >= snaps[snap_i]) {
            char name[64];
            snprintf(name, sizeof name, "snapshot_%dms.png", (int)(snaps[snap_i] * 1000.0f + 0.5f));
            rlDrawRenderBatchActive();
            TakeScreenshot(name);
            if (++snap_i == snap_n) {
                EndDrawing();
                break;
            }
        }
        EndDrawing();
    }

    intro_unload();
    post_unload();
    lightning_unload();
    title_unload(&title);
    pieces_unload();
    ui_font_unload();
    ui_icons_unload();
    music_unload();
    sfx_unload();
    game_unload();
    net_client_destroy(net);
    local_server_destroy(local);
    CloseWindow();
    return 0;
}
