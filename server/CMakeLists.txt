add_executable(ttt_server
    main.c
    server.c
    discovery.c
    matchmaker.c
    match.c
    players.c
)
target_link_libraries(ttt_server PRIVATE ttt_common)
ttt_set_warnings(ttt_server)
