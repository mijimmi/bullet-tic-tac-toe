# Headers in include/, sources in src/.
add_executable(ttt_server
    src/main.c
    src/server.c
    src/discovery.c
    src/matchmaker.c
    src/match.c
    src/players.c
)
target_include_directories(ttt_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(ttt_server PRIVATE ttt_common)
ttt_set_warnings(ttt_server)
