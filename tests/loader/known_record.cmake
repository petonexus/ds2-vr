# Writes the header for a proxy that knows one build: a test program. Run by the build, after the program exists.
#   cmake -DREPO=<source> -DHOST=<program.exe> -DEXE=<the name it runs under> -DOUT=<header> -P known_record.cmake
include(${REPO}/cmake/game_record.cmake)
ds2vr_read_game_record(${REPO}/game.toml)
set(GAME_EXE ${EXE})
file(SIZE "${HOST}" size)
file(SHA256 "${HOST}" hash)
set(GAME_BUILD_COUNT 1)
set(GAME_BUILD_0_VERSION "0.0.0-test")
set(GAME_BUILD_0_SIZE ${size})
set(GAME_BUILD_0_SHA256 ${hash})
ds2vr_write_game_header("${OUT}")
