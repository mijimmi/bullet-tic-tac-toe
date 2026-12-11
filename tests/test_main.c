/*
 * Tiny test runner, no dependencies. Add a function, list it in main().
 * Run with:  ctest --test-dir build --output-on-failure
 */
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "protocol.h"
#include "rating.h"

static int failures = 0;

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n",              \
                    __FILE__, __LINE__, #cond);                       \
            failures++;                                               \
        }                                                             \
    } while (0)

static void test_constants(void)
{
    CHECK(TTT_BOARD_CELLS == 9);
    CHECK(TTT_DISCOVERY_PORT != TTT_DEFAULT_TCP_PORT);
    CHECK(strcmp(ttt_command_name(TTT_CMD_MOVE), "MOVE") == 0);
}

/* TODO: once implemented, add tests for
 *   ttt_parse_command, ttt_nick_is_valid,
 *   ttt_board_play / ttt_board_outcome (every win line, draw, bad moves),
 *   ttt_rating_expected / ttt_rating_update. */

int main(void)
{
    test_constants();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
