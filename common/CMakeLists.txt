# Code shared by server and client. Must never include raylib.h.
# Headers in include/ (public: server, client and tests use them), sources in src/.
add_library(ttt_common STATIC
    src/protocol.c
    src/net.c
    src/board.c
    src/rating.c
    src/round.c         # one round: board + both bullet clocks
    src/set.c           # a match's score: up to 5 rounds, first to 3 wins
)
target_include_directories(ttt_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
ttt_set_warnings(ttt_common)

if(WIN32)
    target_link_libraries(ttt_common PUBLIC ws2_32)
endif()

# rating.c uses pow()/floor(): on Linux (and harmlessly on macOS) that's libm.
if(UNIX)
    target_link_libraries(ttt_common PUBLIC m)
endif()
