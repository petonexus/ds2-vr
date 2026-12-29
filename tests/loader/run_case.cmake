# One case of the loader proof, run by CTest in its own folder of the build tree. The DLL and the programs are copied
# there; nothing leaves the build folder, and nothing is written next to the game.
#   cmake -DCASE=<name> -DWORK=<folder> -DREPO=<source> -DHOST=... -DDYNAMIC_HOST=... -DDLL=... -DKNOWN_DLL=... -DBUSY_DLL=... -P run_case.cmake
include(${REPO}/cmake/game_record.cmake)
ds2vr_read_game_record(${REPO}/game.toml)

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/local")
set(ENV{LOCALAPPDATA} "${WORK}/local")  # where the log goes, so no real folder is touched

# Runs a program of the case, which must exit with 0; its output goes to the variable `out`.
function(run exe)
    execute_process(COMMAND "${WORK}/${exe}" ${ARGN} WORKING_DIRECTORY "${WORK}" TIMEOUT 20
        RESULT_VARIABLE code OUTPUT_VARIABLE text ERROR_VARIABLE errors)
    if(NOT code STREQUAL "0")
        message(FATAL_ERROR "${exe} ${ARGN} ended with ${code}\n${text}\n${errors}")
    endif()
    set(out "${text}" PARENT_SCOPE)
endfunction()

function(expect text pattern what)
    if(NOT text MATCHES "${pattern}")
        message(FATAL_ERROR "${what}: expected /${pattern}/ in\n${text}")
    endif()
endfunction()

function(log_lines file out)
    file(STRINGS "${file}" lines)
    list(LENGTH lines n)
    set(${out} ${n} PARENT_SCOPE)
endfunction()

if(CASE STREQUAL "foreign")
    # Not the game: a program that happens to load the proxy. It forwards, and writes and starts nothing.
    file(COPY_FILE "${HOST}" "${WORK}/host.exe")
    file(COPY_FILE "${DLL}" "${WORK}/version.dll")
    run(host.exe --wait-ms 500)
    string(TOLOWER "${out}" lowered)  # the loader writes the name as the import spells it: VERSION.dll
    expect("${lowered}" "proxy=[^\n]*\\\\cases\\\\foreign\\\\version.dll" "the proxy was loaded from the case folder")
    expect("${out}" "exports=17" "all exports offered")
    expect("${out}" "host ok" "the host finished")
    file(GLOB_RECURSE logs "${WORK}/*.log")
    if(logs)
        message(FATAL_ERROR "a program that is not ${GAME_EXE} got a log: ${logs}")
    endif()

elseif(CASE STREQUAL "unknown")
    # The game's name, a build the record does not know. Logs once, starts nothing, the process runs on.
    file(COPY_FILE "${HOST}" "${WORK}/${GAME_EXE}")
    file(COPY_FILE "${DLL}" "${WORK}/version.dll")
    run(${GAME_EXE} --wait-for local/ds2vr/ds2vr.log "unknown build")
    expect("${out}" "host ok" "the game's process ran to its end")
    file(READ "${WORK}/local/ds2vr/ds2vr.log" log)
    expect("${log}" "unknown build: wanted ${GAME_BUILD_0_VERSION} \\(${GAME_BUILD_0_SIZE} bytes, SHA-256 ${GAME_BUILD_0_SHA256}\\)" "the log names the build it wanted")
    expect("${log}" "found ${GAME_EXE} with [0-9]+ bytes" "the log says what it found")
    if(log MATCHES "ready|VR stays off|found all")
        message(FATAL_ERROR "an unknown build was started:\n${log}")
    endif()
    log_lines("${WORK}/local/ds2vr/ds2vr.log" first)
    # The loader writes on a worker thread. Keep the previous log as a truncation test, but make sure --wait-for
    # cannot match its text and exit while the second start is still writing.
    string(REPLACE "unknown build" "previous start" previous "${log}")
    file(WRITE "${WORK}/local/ds2vr/ds2vr.log" "${previous}")
    run(${GAME_EXE} --wait-for local/ds2vr/ds2vr.log "unknown build")
    file(READ "${WORK}/local/ds2vr/ds2vr.log" current)
    expect("${current}" "unknown build: wanted ${GAME_BUILD_0_VERSION}" "the second start wrote a new log")
    log_lines("${WORK}/local/ds2vr/ds2vr.log" second)
    if(NOT first EQUAL second)
        message(FATAL_ERROR "the log grew from ${first} to ${second} lines over two starts")
    endif()
    file(GLOB beside LIST_DIRECTORIES true RELATIVE "${WORK}" "${WORK}/*")
    if(NOT beside STREQUAL "${GAME_EXE};local;version.dll")
        message(FATAL_ERROR "something was left beside the game: ${beside}")
    endif()
    file(READ "${WORK}/local/ds2vr/ds2vr.log" bytes HEX)
    if(bytes MATCHES "^efbbbf")
        message(FATAL_ERROR "the log starts with a byte order mark")
    endif()

elseif(CASE STREQUAL "known")
    # The proxy built with the host's own size and hash as the only known build, run as the game's executable.
    file(COPY_FILE "${HOST}" "${WORK}/${GAME_EXE}")
    file(COPY_FILE "${KNOWN_DLL}" "${WORK}/version.dll")
    run(${GAME_EXE} --wait-for local/ds2vr/ds2vr.log "VR stays off")
    expect("${out}" "host ok" "the game's process ran to its end")
    file(READ "${WORK}/local/ds2vr/ds2vr.log" log)
    expect("${log}" "ready: ${GAME_EXE} is build 0.0.0-test" "the log says ready")
    # The host has none of the game's code, so the mod must step aside and name what it did not find.
    expect("${log}" "ready[^\n]*\n[^\n]*VR stays off: StreamingManager constructor is not there" "Start looked for the game's code")
    if(log MATCHES "unknown")
        message(FATAL_ERROR "a known build was called unknown:\n${log}")
    endif()
    # A log that cannot be written must not cost the player the game.
    file(REMOVE "${WORK}/local/ds2vr/ds2vr.log")
    file(MAKE_DIRECTORY "${WORK}/local/ds2vr/ds2vr.log")
    run(${GAME_EXE} --wait-ms 500)
    expect("${out}" "host ok" "the game's process ran on without a log")

elseif(CASE STREQUAL "race")
    file(COPY_FILE "${HOST}" "${WORK}/host.exe")
    file(COPY_FILE "${DLL}" "${WORK}/version.dll")
    foreach(round RANGE 1 40)
        run(host.exe --race)
        expect("${out}" "race=16 threads" "round ${round}")
    endforeach()

elseif(CASE STREQUAL "busy")
    file(COPY_FILE "${HOST}" "${WORK}/host.exe")
    file(COPY_FILE "${BUSY_DLL}" "${WORK}/busy.dll")
    file(COPY_FILE "${DLL}" "${WORK}/version.dll")
    run(host.exe --busy)  # two threads that wait for each other would end it by the time limit
    expect("${out}" "busy ok" "a library loads and the game calls at the same time")

elseif(CASE STREQUAL "dynamic")
    file(COPY_FILE "${DYNAMIC_HOST}" "${WORK}/dynamic_host.exe")
    file(COPY_FILE "${DLL}" "${WORK}/version.dll")
    run(dynamic_host.exe --cycles 50)  # not the game: loads and unloads early, many times
    expect("${out}" "dynamic ok: 50 loads" "unload cycles")
    # As the game: the thread the DLL started is still running when the program lets go of it.
    file(COPY_FILE "${DYNAMIC_HOST}" "${WORK}/${GAME_EXE}")
    run(${GAME_EXE} --cycles 1 --wait-for local/ds2vr/ds2vr.log "unknown build")
    expect("${out}" "dynamic ok: 1 loads" "early unload in the game's process")

else()
    message(FATAL_ERROR "no such case: ${CASE}")
endif()
