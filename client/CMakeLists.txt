# raylib: use a system install if present (e.g. `brew install raylib`),
# otherwise download and build it once into the build folder.
find_package(raylib 5.0 QUIET)
if(NOT raylib_FOUND)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES    OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib
        URL https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(raylib)
endif()

# Headers in include/, sources in src/, both grouped the same way:
#   scenes/  one screen each       gfx/  drawing and effects       net/  sockets
# Include them by group: #include "net/net_client.h".
add_executable(ttt_client
    src/main.c                # window, scene switching, input
    src/net/net_client.c      # discovery + TCP (never includes raylib.h)
)
target_include_directories(ttt_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(ttt_client PRIVATE ttt_common raylib)
ttt_set_warnings(ttt_client)

if(APPLE)
    target_link_libraries(ttt_client PRIVATE
        "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()

# Copy assets/ next to the executable so the game can load "assets/...".
add_custom_command(TARGET ttt_client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${PROJECT_SOURCE_DIR}/assets
            $<TARGET_FILE_DIR:ttt_client>/assets
    COMMENT "Copying assets next to ttt_client"
)
