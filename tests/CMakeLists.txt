add_executable(ttt_tests test_main.c)
target_link_libraries(ttt_tests PRIVATE ttt_common)
ttt_set_warnings(ttt_tests)
add_test(NAME ttt_tests COMMAND ttt_tests)
