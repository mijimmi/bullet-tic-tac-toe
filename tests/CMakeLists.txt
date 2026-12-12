# The local referee (client/src/net/local_server.c) is plain C with no
# raylib, so it's built into the tests too: they play whole matches with it.
add_executable(ttt_tests
    test_main.c
    ${PROJECT_SOURCE_DIR}/client/src/net/local_server.c
)
target_include_directories(ttt_tests PRIVATE ${PROJECT_SOURCE_DIR}/client/include)
target_link_libraries(ttt_tests PRIVATE ttt_common)
ttt_set_warnings(ttt_tests)
add_test(NAME ttt_tests COMMAND ttt_tests)
