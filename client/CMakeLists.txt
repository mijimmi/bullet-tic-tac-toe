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
#   audio/   sound effects and music
# Include them by group: #include "gfx/backdrop.h".
add_executable(ttt_client
    src/main.c                # window, scene switching, input
    src/scenes/title.c        # title screen: logo, characters, nickname, Play
    src/scenes/credits.c      # the team, over the title (CREDITS button)
    src/scenes/settings.c     # volume sliders, over the title (SETTINGS button)
    src/scenes/intro.c        # X slash + O smash: the opening, and the Play transition
    src/scenes/queue.c        # "finding a foe": your stats, LEAVE
    src/scenes/match_found.c  # "match found" / "round N": both players, X/O coin flip, READY
    src/scenes/game.c         # the board: clocks, moves, round result, REMATCH / LEAVE MATCH
    src/scenes/alert.c        # "disconnected" / "left the match" over any screen
    src/gfx/backdrop.c        # code-drawn background shared by all scenes
    src/gfx/lightning.c       # the strike down the versus seam
    src/gfx/fx.c              # pixel-effect helpers (layers, inking, random)
    src/gfx/rig.c             # spring-driven secondary motion for character sprites
    src/gfx/post.c            # color grade + quantize filter over the whole frame
    src/gfx/strikes.c         # slash / hammer effects on the board, and breaking it
    src/gfx/ui.c              # shared menu look: palette, pixel icons, buttons
    src/gfx/stats.c           # streak / wins / draws / losses row
    src/gfx/pieces.c          # board + X / O art (placeholders until the PNGs exist)
    src/audio/sfx.c           # sound effects and how loud each one plays
    src/audio/music.c         # menu, queue and match music: the track list, fades
    src/net/net_client.c      # discovery + TCP (never includes raylib.h)
    src/net/profile.c         # your rating, wins, losses, streak from the server
    src/net/local_server.c    # --local: a stand-in server for testing alone (no raylib)
)
target_include_directories(ttt_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(ttt_client PRIVATE ttt_common raylib)
ttt_set_warnings(ttt_client)

if(WIN32)
    target_sources(ttt_client PRIVATE icon.rc)   # the .exe's icon (tools/make_icon.py)
endif()

if(APPLE)
    target_link_libraries(ttt_client PRIVATE
        "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()

# Copy assets/ next to the executable so the game can load "assets/...".
# Runs on every build, after ttt_client (not only when the code relinks),
# so edited art shows up after a plain rebuild. copy_directory_if_different needs CMake 3.26;
# older ones fall back to copy_directory.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
    set(TTT_COPY_DIR copy_directory_if_different)
else()
    set(TTT_COPY_DIR copy_directory)
endif()
add_custom_target(ttt_client_assets ALL
    COMMAND ${CMAKE_COMMAND} -E ${TTT_COPY_DIR}
            ${PROJECT_SOURCE_DIR}/assets
            $<TARGET_FILE_DIR:ttt_client>/assets
    COMMENT "Copying assets next to ttt_client"
)
