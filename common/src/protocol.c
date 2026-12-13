#include "protocol.h"

#include <string.h>

/* Copies src into dst (size dst_len), cutting it to fit, always ending in '\0'. */
static void copy_arg(char *dst, size_t dst_len, const char *src)
{
    size_t n;
    if (!dst || dst_len == 0)
        return;
    n = strlen(src);
    if (n >= dst_len)
        n = dst_len - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

ttt_command ttt_parse_command(const char *line, char *arg, size_t arg_len)
{
    const char *space;
    size_t word_len;
    int cmd;

    copy_arg(arg, arg_len, "");   /* empty unless we find a command with an argument */
    if (!line)
        return TTT_CMD_UNKNOWN;

    /* "MOVE 4": the keyword runs up to the first space, the argument after it. */
    space = strchr(line, ' ');
    word_len = space ? (size_t)(space - line) : strlen(line);
    if (word_len == 0)
        return TTT_CMD_UNKNOWN;

    /* Compare with every command's name; same length too, so "MOVES" isn't "MOVE". */
    for (cmd = TTT_CMD_LOGIN; cmd <= TTT_CMD_QUIT; cmd++) {
        const char *name = ttt_command_name((ttt_command)cmd);
        if (strlen(name) == word_len && strncmp(line, name, word_len) == 0) {
            if (space)
                copy_arg(arg, arg_len, space + 1);
            return (ttt_command)cmd;
        }
    }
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
    size_t i, n;

    if (!nick)
        return 0;
    n = strlen(nick);
    if (n < 1 || n > TTT_MAX_NICK)
        return 0;
    /* Spelled out rather than isalnum(), which depends on the locale. */
    for (i = 0; i < n; i++) {
        char c = nick[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}
