cmake_minimum_required(VERSION 3.16)
project(bullet_tictactoe LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(TTT_BUILD_SERVER "Build the matchmaking server"            ON)
option(TTT_BUILD_CLIENT "Build the raylib client (fetches raylib)" ON)
option(TTT_BUILD_TESTS  "Build unit tests"                         ON)

# Warnings are applied per target (not globally) so raylib's own
# sources are not compiled with our flags.
function(ttt_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:/W4>)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic>")
    endif()
endfunction()

add_subdirectory(common)

if(TTT_BUILD_SERVER)
    add_subdirectory(server)
endif()

if(TTT_BUILD_CLIENT)
    add_subdirectory(client)
endif()

if(TTT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
