/*
 * ttt_server - matchmaker and referee.
 *
 * Usage: ttt_server [--port N] [--name NAME] [--stats FILE]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "protocol.h"
#include "server.h"

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [--port N] [--name NAME] [--stats FILE]\n"
            "  --port   TCP port for games (default %d)\n"
            "  --name   name shown to clients (default \"ttt-server\")\n"
            "  --stats  stats file (default \"stats.txt\"; \"\" = memory only)\n",
            prog, TTT_DEFAULT_TCP_PORT);
}

int main(int argc, char **argv)
{
    server_config cfg = { TTT_DEFAULT_TCP_PORT, "ttt-server", "stats.txt" };
    int i, rc;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            cfg.tcp_port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            cfg.name = argv[++i];
        } else if (strcmp(argv[i], "--stats") == 0 && i + 1 < argc) {
            cfg.stats_path = argv[++i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    if (ttt_net_init() != 0) {
        fprintf(stderr, "network init failed\n");
        return 1;
    }
    rc = server_run(&cfg);
    ttt_net_shutdown();
    return rc;
}
