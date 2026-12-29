# Proof for the loader without the game. Every case runs in its own folder of the build tree.
set(loader_include ${PROJECT_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/generated)

function(loader_unit_test name)  # name_tests.cpp, linked with whatever follows
    add_executable(loader_${name}_tests ${name}_tests.cpp ${ARGN})
    add_test(NAME loader_${name} COMMAND loader_${name}_tests)
    test_build(loader_${name} unit loader_${name}_tests)
endfunction()

loader_unit_test(loader)
target_link_libraries(loader_loader_tests PRIVATE loader_live)
foreach(case off records)
    add_test(NAME loader_report_rotation_${case} COMMAND loader_loader_tests --report-rotation-${case})
    test_build(loader_report_rotation_${case} unit loader_loader_tests)
endforeach()
loader_unit_test(exports)
target_link_libraries(loader_exports_tests PRIVATE proxy_exports)
target_include_directories(loader_exports_tests PRIVATE ${loader_include})

# The programs that stand in for the game. The Windows version.lib, not ours: ours is out of the way (src/loader).
add_executable(loader_host host.cpp)
set_target_properties(loader_host PROPERTIES OUTPUT_NAME host)
target_link_libraries(loader_host PRIVATE version)
add_executable(loader_dynamic_host dynamic_host.cpp)
set_target_properties(loader_dynamic_host PROPERTIES OUTPUT_NAME dynamic_host)

# A version.dll in `folder` from the same sources, whose only known build is `program` itself, seen as the game under the
# name `exe`.
function(add_known_proxy name folder program exe)
    set(known_dir ${CMAKE_CURRENT_BINARY_DIR}/${name}_record)
    set(tests ${PROJECT_SOURCE_DIR}/tests/loader)
    add_custom_command(OUTPUT ${known_dir}/loader/game_record.h
        COMMAND ${CMAKE_COMMAND} -DREPO=${PROJECT_SOURCE_DIR} -DHOST=$<TARGET_FILE:${program}> -DEXE=${exe}
                -DOUT=${known_dir}/loader/game_record.h -P ${tests}/known_record.cmake
        DEPENDS ${program} ${tests}/known_record.cmake ${PROJECT_SOURCE_DIR}/cmake/game_record.cmake
                ${PROJECT_SOURCE_DIR}/game.toml
        VERBATIM)
    add_proxy(${name} ${folder} ${known_dir} ${ARGN})
    target_sources(${name} PRIVATE ${known_dir}/loader/game_record.h)
endfunction()
add_known_proxy(loader_known_dll ${CMAKE_CURRENT_BINARY_DIR}/known_dll loader_host ${GAME_EXE} loader_live)

add_library(loader_busy_dll SHARED busy_dll.cpp)
target_link_libraries(loader_busy_dll PRIVATE version)

foreach(case foreign unknown known race busy dynamic)
    add_test(NAME loader_${case} COMMAND ${CMAKE_COMMAND}
        -DCASE=${case} -DREPO=${PROJECT_SOURCE_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cases/${case}
        -DHOST=$<TARGET_FILE:loader_host> -DDYNAMIC_HOST=$<TARGET_FILE:loader_dynamic_host>
        -DDLL=$<TARGET_FILE:loader_dll> -DKNOWN_DLL=$<TARGET_FILE:loader_known_dll>
        -DBUSY_DLL=$<TARGET_FILE:loader_busy_dll>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/run_case.cmake)
    if(case STREQUAL "known")
        test_build(loader_known unit loader_host loader_known_dll)
    elseif(case STREQUAL "dynamic")
        test_build(loader_dynamic unit loader_dynamic_host loader_dll)
    elseif(case STREQUAL "busy")
        test_build(loader_busy unit loader_host loader_dll loader_busy_dll)
    else()
        test_build(loader_${case} unit loader_host loader_dll)
    endif()
    set_tests_properties(loader_${case} PROPERTIES TIMEOUT 120)
endforeach()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(loader_player_report_tests player_report_tests.cpp)
target_link_libraries(loader_player_report_tests PRIVATE player_support)
add_test(NAME loader_player_report COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/player_report_test.py
    $<TARGET_FILE:loader_player_report_tests>)
test_build(loader_player_report unit loader_player_report_tests)

add_executable(loader_player_measure_tests player_measure_tests.cpp)
target_link_libraries(loader_player_measure_tests PRIVATE player_support)
add_test(NAME loader_player_measure COMMAND loader_player_measure_tests)
test_build(loader_player_measure unit loader_player_measure_tests)
