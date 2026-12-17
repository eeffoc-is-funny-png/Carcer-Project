# The game executable: PS2Recomp's runtime and IOP, the code generated from
# the user's disc, and carcer's host (main.cpp, patches).
#
# Configured by `carcer prepare` with -DCARCER_STAGE=<cache>/<serial>/stage,
# a copy of the runtime sources with the generated code inside. Nothing here
# reads or holds game data.

cmake_minimum_required(VERSION 3.21)

# CarcerRelease: PS2Recomp's MSVC Release flags (cmake/ReleaseMode.cmake)
# without whole-program optimisation. /GL and /LTCG over hundreds of MB of
# generated code take hours and more memory than most PCs have.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE CarcerRelease CACHE STRING "" FORCE)
endif()
set(CARCER_OPT_FLAGS "/O2 /Ob2 /Oi /Gy /Gw /GF /Zc:inline /fp:fast /DNDEBUG /arch:AVX2 /GS-")
set(CMAKE_C_FLAGS_CARCERRELEASE "${CARCER_OPT_FLAGS}" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS_CARCERRELEASE "${CARCER_OPT_FLAGS} /Qspectre-" CACHE STRING "" FORCE)
set(CMAKE_EXE_LINKER_FLAGS_CARCERRELEASE "/OPT:REF /MAP" CACHE STRING "" FORCE)
set(CMAKE_SHARED_LINKER_FLAGS_CARCERRELEASE "/OPT:REF" CACHE STRING "" FORCE)
set(CMAKE_MODULE_LINKER_FLAGS_CARCERRELEASE "" CACHE STRING "" FORCE)
set(CMAKE_STATIC_LINKER_FLAGS_CARCERRELEASE "" CACHE STRING "" FORCE)
set(PS2X_ENABLE_LTO OFF CACHE BOOL "" FORCE)

project(CarcerGame LANGUAGES C CXX)

if(NOT CARCER_STAGE OR NOT EXISTS "${CARCER_STAGE}/ps2xRuntime/CMakeLists.txt")
    message(FATAL_ERROR "Set CARCER_STAGE to the staged runtime tree (carcer prepare does this).")
endif()

option(CARCER_DEBUG_UI "Build the runtime's debug panel (F-key overlay)" ON)
option(CARCER_CONSOLE "Show a console window beside the game" ON)

# PS2Recomp's options, fixed for this build.
set(PS2X_ENABLE_DEBUG_UI ${CARCER_DEBUG_UI} CACHE BOOL "" FORCE)
set(PS2X_SHOW_WINDOWS_CONSOLE ${CARCER_CONSOLE} CACHE BOOL "" FORCE)
set(PS2X_ENABLE_SCCACHE OFF CACHE BOOL "" FORCE)
set(PS2X_ENABLE_AGRESSIVE_LOGS OFF CACHE BOOL "" FORCE)
set(PS2X_ENABLE_RUNTIME_LOGS ON CACHE BOOL "" FORCE)
# FMV decoding needs an FFmpeg build; off until it is wired up.
set(PS2X_ENABLE_FFMPEG OFF CACHE BOOL "" FORCE)

add_subdirectory("${CARCER_STAGE}/ps2xIOP" ps2xIOP)
add_subdirectory("${CARCER_STAGE}/ps2xRuntime" ps2xRuntime)

set_target_properties(ps2EntryRunner PROPERTIES
    OUTPUT_NAME carcer-game
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_CARCERRELEASE "${CMAKE_BINARY_DIR}"
)
