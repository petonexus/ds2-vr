# Reads game.toml, the only record of the game, and writes the C++ header the loader compiles in.
# Every field is required: a loader that does not know its game would act on the wrong program.

# `key = "text"` or `key = 123` in `block`, or a configure error that names what is missing.
function(ds2vr_toml_value out block key where)
    if("${block}" MATCHES "(^|\n)[ \t]*${key}[ \t]*=[ \t]*\"([^\"\n]*)\"")
        set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
    elseif("${block}" MATCHES "(^|\n)[ \t]*${key}[ \t]*=[ \t]*([0-9]+)[ \t]*(\n|$)")
        set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "game.toml: ${where} has no `${key}`")
    endif()
endfunction()

# Sets GAME_EXE, GAME_BUILD_COUNT and GAME_BUILD_<n>_VERSION, _SIZE and _SHA256 (n from 0) in the caller's scope.
function(ds2vr_read_game_record toml)
    file(READ "${toml}" text)
    string(REGEX REPLACE "(^|\n)[ \t]*#[^\n]*" "\\1" text "${text}")

    if(NOT "${text}" MATCHES "\\[game\\]([^[]*)")
        message(FATAL_ERROR "game.toml: no [game] section")
    endif()
    ds2vr_toml_value(exe "${CMAKE_MATCH_1}" exe "[game]")
    if(NOT exe MATCHES "^[A-Za-z0-9._-]+\\.exe$")
        message(FATAL_ERROR "game.toml: [game] exe `${exe}` is not a plain file name ending in .exe")
    endif()
    set(GAME_EXE "${exe}" PARENT_SCOPE)

    set(rest "${text}")
    set(count 0)
    while("${rest}" MATCHES "\\[\\[build\\]\\]([^[]*)(.*)$")
        set(block "${CMAKE_MATCH_1}")
        set(rest "${CMAKE_MATCH_2}")
        set(where "[[build]] number ${count}")
        ds2vr_toml_value(version "${block}" version "${where}")
        ds2vr_toml_value(size "${block}" size "${where}")
        ds2vr_toml_value(sha256 "${block}" sha256 "${where}")
        string(LENGTH "${sha256}" digits)
        if(NOT version MATCHES "^[A-Za-z0-9._-]+$" OR NOT sha256 MATCHES "^[0-9a-f]+$" OR NOT digits EQUAL 64)
            message(FATAL_ERROR "game.toml: ${where} needs a plain version and a 64 digit lowercase sha256")
        endif()
        set(GAME_BUILD_${count}_VERSION "${version}" PARENT_SCOPE)
        set(GAME_BUILD_${count}_SIZE "${size}" PARENT_SCOPE)
        set(GAME_BUILD_${count}_SHA256 "${sha256}" PARENT_SCOPE)
        math(EXPR count "${count} + 1")
    endwhile()
    if(count EQUAL 0)
        message(FATAL_ERROR "game.toml: no [[build]]")
    endif()
    set(GAME_BUILD_COUNT ${count} PARENT_SCOPE)
endfunction()

# Writes `out` from the variables ds2vr_read_game_record set in this scope. The file changes only when the record does.
function(ds2vr_write_game_header out)
    set(builds "")
    math(EXPR last "${GAME_BUILD_COUNT} - 1")
    foreach(n RANGE ${last})
        string(APPEND builds "    {\"${GAME_BUILD_${n}_VERSION}\", ${GAME_BUILD_${n}_SIZE}ULL, \"${GAME_BUILD_${n}_SHA256}\"},\n")
    endforeach()
    file(CONFIGURE OUTPUT "${out}" NEWLINE_STYLE UNIX @ONLY CONTENT
"// Generated from game.toml by cmake/game_record.cmake. Do not edit.
#pragma once
#include \"loader/identify.h\"

namespace ds2vr::game {

inline constexpr wchar_t kExe[] = L\"${GAME_EXE}\";

inline constexpr Build kBuilds[] = {
${builds}};

}  // namespace ds2vr::game
")
endfunction()
