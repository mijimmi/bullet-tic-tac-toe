#include "server.h"

#include <stdio.h>

#include "discovery.h"
#include "matchmaker.h"
#include "net.h"
#include "players.h"
#include "protocol.h"

int server_run(const server_config *cfg)
{
    printf("[server] '%s' would listen on TCP %d, discovery on UDP %d\n",
           cfg->name, cfg->tcp_port, TTT_DISCOVERY_PORT);

    /* TODO(networking):
     *  - create, bind and listen on the TCP socket (SO_REUSEADDR)
     *  - discovery_open()
     *  - players_load(cfg->stats_path)
     *  - loop: select() -> accept / discovery_handle / read lines /
     *          dispatch commands / matchmaker_tick / match clocks
     *  - on client disconnect mid-game: opponent wins by FORFEIT
     */

    printf("[server] not implemented yet - see docs/ARCHITECTURE.md\n");
    return 0;
}
