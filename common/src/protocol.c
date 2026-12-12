#include "protocol.h"

#include <string.h>

ttt_command ttt_parse_command(const char *line, char *arg, size_t arg_len)
{
    /* TODO(networking): split "<KEYWORD> [arg]", match the keyword
     * (case-sensitive, see docs/PROTOCOL.md), copy arg if present. */
    (void)line;
    if (arg && arg_len > 0)
        arg[0] = '\0';
    return TTT_CMD_UNKNOWN;
}

const char *ttt_command_name(ttt_command cmd)
{
    switch (cmd) {
    case TTT_CMD_LOGIN: return "LOGIN";
    case TTT_CMD_JOIN:  return "JOIN";
    case TTT_CMD_LEAVE: return "LEAVE";
    case TTT_CMD_MOVE:  return "MOVE";
    case TTT_CMD_READY: return "READY";
    case TTT_CMD_REMATCH: return "REMATCH";
    case TTT_CMD_STATS: return "STATS";
    case TTT_CMD_PING:  return "PING";
    case TTT_CMD_QUIT:  return "QUIT";
    default:            return "UNKNOWN";
    }
}

int ttt_nick_is_valid(const char *nick)
{
    /* TODO(networking): enforce length and allowed characters. */
    (void)nick;
    return 0;
}
