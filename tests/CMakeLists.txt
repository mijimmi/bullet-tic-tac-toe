# The local referee (client/src/net/local_server.c) is plain C with no
# raylib, so it's built into the tests too: they play whole matches with it.
# The server's matchmaker, match state and stats store are pure logic (no
# sockets), so they're tested here too. net_client.c is socket code with no
# raylib: its tests talk to it over the loopback interface.
add_executable(ttt_tests
    test_main.c
    ${PROJECT_SOURCE_DIR}/client/src/net/local_server.c
    ${PROJECT_SOURCE_DIR}/client/src/net/net_client.c
    ${PROJECT_SOURCE_DIR}/server/src/match.c
    ${PROJECT_SOURCE_DIR}/server/src/matchmaker.c
    ${PROJECT_SOURCE_DIR}/server/src/players.c
)
target_include_directories(ttt_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/client/include
    ${PROJECT_SOURCE_DIR}/server/include
)
target_link_libraries(ttt_tests PRIVATE ttt_common)
ttt_set_warnings(ttt_tests)
add_test(NAME ttt_tests COMMAND ttt_tests)
