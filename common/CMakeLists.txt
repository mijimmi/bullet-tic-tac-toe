# Code shared by server and client. Must never include raylib.h.
add_library(ttt_common STATIC
    protocol.c
    net.c
    board.c
    rating.c
)
target_include_directories(ttt_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
ttt_set_warnings(ttt_common)

if(WIN32)
    target_link_libraries(ttt_common PUBLIC ws2_32)
endif()
