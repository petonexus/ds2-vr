# Proof that the mod's code changes while the game runs, with stand-ins for both.
set(mods ${CMAKE_CURRENT_BINARY_DIR}/mods)

function(add_small_mod name adds)
    add_library(small_${name} SHARED small_mod.cpp)
    set_target_properties(small_${name} PROPERTIES OUTPUT_NAME ${name} RUNTIME_OUTPUT_DIRECTORY ${mods})
    target_include_directories(small_${name} PRIVATE ${PROJECT_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/generated)
    target_compile_definitions(small_${name} PRIVATE SMALL_MOD_NAME="${name}" SMALL_MOD_ADDS=${adds} ${ARGN})
    add_dependencies(small_mods small_${name})
endfunction()
add_custom_target(small_mods)
add_small_mod(adds_one 1)
add_small_mod(adds_two 2)
add_small_mod(refuses 1 SMALL_MOD_REFUSES)
add_small_mod(stranger 1 SMALL_MOD_STRANGER)
add_small_mod(faults 1 SMALL_MOD_FAULTS)
add_small_mod(loops 1 SMALL_MOD_LOOPS)
add_small_mod(finds 1 SMALL_MOD_FINDS)

add_executable(host_tests host_tests.cpp)
add_dependencies(host_tests small_mods)
target_include_directories(host_tests PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(host_tests PRIVATE loader_live)
foreach(case swap queue_poll finds broken faults stuck edge hundred)
    add_test(NAME live_${case} COMMAND host_tests ${mods} ${case})
    test_build(live_${case} unit host_tests)
    set_tests_properties(live_${case} PROPERTIES TIMEOUT 120)
endforeach()

add_executable(viewpoint_test viewpoint_test.cpp)
target_link_libraries(viewpoint_test PRIVATE loader_live)
add_test(NAME live_viewpoint COMMAND viewpoint_test)
test_build(live_viewpoint unit viewpoint_test)
set_tests_properties(live_viewpoint PROPERTIES TIMEOUT 15)

add_executable(headset_test headset_test.cpp)
target_link_libraries(headset_test PRIVATE loader_live)
add_test(NAME live_headset COMMAND headset_test)
test_build(live_headset unit headset_test)
set_tests_properties(live_headset PROPERTIES TIMEOUT 15)

# Keep timing measurements out of the other stress tests.
set_tests_properties(live_hundred PROPERTIES RUN_SERIAL TRUE)

# The pad commands, the session's lease and Start, as a game reading XInput sees them. A fake XInput DLL stands in for the pad.
add_library(pad_xinput_fixture SHARED xinput_fixture.cpp)
set_target_properties(pad_xinput_fixture PROPERTIES OUTPUT_NAME xinput1_4
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture")
add_executable(pad_test pad_test.cpp)
target_link_libraries(pad_test PRIVATE loader_live runtimeobject)
add_test(NAME live_pad COMMAND pad_test $<TARGET_FILE:pad_xinput_fixture>)
test_build(live_pad unit pad_test pad_xinput_fixture)
set_tests_properties(live_pad PROPERTIES TIMEOUT 20)

# The stand-in for the game, with a steam_api64.dll of its own and a version.dll that knows it as the game.
set(game ${CMAKE_CURRENT_BINARY_DIR}/game)
add_library(fake_steam SHARED ${PROJECT_SOURCE_DIR}/lab/fake_steam.cpp)
set_target_properties(fake_steam PROPERTIES OUTPUT_NAME steam_api64 RUNTIME_OUTPUT_DIRECTORY ${game})
add_executable(splash_test splash_test.cpp)
target_link_libraries(splash_test PRIVATE ds2)
add_dependencies(splash_test fake_steam)
add_test(NAME live_splash COMMAND splash_test $<TARGET_FILE:fake_steam>)
test_build(live_splash unit splash_test)
set_tests_properties(live_splash PROPERTIES TIMEOUT 20)

add_executable(menu_test menu_test.cpp)
target_link_libraries(menu_test PRIVATE ds2)
add_dependencies(menu_test fake_steam)
add_test(NAME live_menu COMMAND menu_test $<TARGET_FILE:fake_steam>)
test_build(live_menu unit menu_test)
set_tests_properties(live_menu PROPERTIES TIMEOUT 20)

add_executable(head_pulse_test head_pulse_test.cpp)
target_link_libraries(head_pulse_test PRIVATE ds2)
add_test(NAME live_head_pulse COMMAND head_pulse_test)
test_build(live_head_pulse unit head_pulse_test)

add_executable(view_probe_test view_probe_test.cpp)
target_link_libraries(view_probe_test PRIVATE loader_live)
add_test(NAME live_view_probe COMMAND view_probe_test $<TARGET_FILE:fake_steam> $<TARGET_FILE:mod_dll>)
test_build(live_view_probe unit view_probe_test fake_steam mod_dll)
set_tests_properties(live_view_probe PROPERTIES TIMEOUT 20)

add_executable(arm_probe_test arm_probe_test.cpp)
target_link_libraries(arm_probe_test PRIVATE loader_live ds2)
add_test(NAME live_arm_probe COMMAND arm_probe_test $<TARGET_FILE:fake_steam> $<TARGET_FILE:mod_dll>)
test_build(live_arm_probe unit arm_probe_test fake_steam mod_dll)
set_tests_properties(live_arm_probe PROPERTIES TIMEOUT 20)

add_executable(fake_game ${PROJECT_SOURCE_DIR}/lab/game.cpp)
set_target_properties(fake_game PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${game})
target_link_libraries(fake_game PRIVATE decima render lab_scene fake_steam version xinput user32 ws2_32 d3d12 dxgi)
add_known_proxy(fake_game_host ${game} fake_game fake_game.exe loader_live)

# Two builds of a VR mod for it, told apart by a colour.
function(add_lab_mod colour)
    add_library(lab_mod_${colour} SHARED ${PROJECT_SOURCE_DIR}/lab/mod.cpp)
    set_target_properties(lab_mod_${colour} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${mods})
    target_include_directories(lab_mod_${colour} PRIVATE ${CMAKE_BINARY_DIR}/generated)
    target_compile_definitions(lab_mod_${colour} PRIVATE "LAB_MOD_COLOUR=${ARGN}")
    target_link_libraries(lab_mod_${colour} PRIVATE render lab_scene)
endfunction()
add_lab_mod(magenta "0.9f,0.1f,0.9f")
add_lab_mod(cyan "0.1f,0.9f,0.9f")

add_executable(game_test game_test.cpp)
target_include_directories(game_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(game_test PRIVATE render d3d12 dxgi dbghelp)
add_test(NAME live_game COMMAND game_test $<TARGET_FILE:fake_game> ${mods} $<TARGET_FILE:mod_dll>)
test_build(live_game sim game_test fake_game fake_game_host lab_mod_magenta lab_mod_cyan mod_dll)

add_executable(present_sources_test present_sources_test.cpp)
target_include_directories(present_sources_test PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_test(NAME live_present_sources COMMAND present_sources_test)
test_build(live_present_sources unit present_sources_test)
set_tests_properties(live_present_sources PROPERTIES TIMEOUT 10)

add_executable(present_test present_test.cpp)
target_include_directories(present_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(present_test PRIVATE render)
add_test(NAME live_present COMMAND present_test $<TARGET_FILE:fake_game> $<TARGET_FILE:mod_dll>)
test_build(live_present sim present_test fake_game fake_game_host mod_dll)
set_tests_properties(live_present PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE)

add_library(present_sbs_mod SHARED present_sbs_mod.cpp)
set_target_properties(present_sbs_mod PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${mods})
target_include_directories(present_sbs_mod PRIVATE ${PROJECT_SOURCE_DIR}/lab ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(present_sbs_mod PRIVATE render)
add_executable(present_sbs_test present_sbs_test.cpp)
target_include_directories(present_sbs_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(present_sbs_test PRIVATE render)
add_test(NAME live_present_sbs COMMAND present_sbs_test $<TARGET_FILE:fake_game> $<TARGET_FILE:present_sbs_mod>)
test_build(live_present_sbs sim present_sbs_test fake_game fake_game_host present_sbs_mod)
set_tests_properties(live_present_sbs PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)

add_executable(vr_test vr_test.cpp)
target_include_directories(vr_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(vr_test PRIVATE render)
add_test(NAME live_vr COMMAND vr_test $<TARGET_FILE:fake_game> $<TARGET_FILE:mod_dll>)
test_build(live_vr sim vr_test fake_game fake_game_host mod_dll)
set_tests_properties(live_vr PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
# This case measures the longest frame during a DLL swap. Keep other GPU work off its timeline.
set_tests_properties(live_game PROPERTIES RUN_SERIAL TRUE)

# The mod's own VR session over ports that stand for the game: two eyes, many versions in a row, faults.
function(add_eyes_mod name)
    add_library(${name} SHARED vr_eyes_mod.cpp)
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${mods})
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/lab ${CMAKE_BINARY_DIR}/generated)
    if(ARGN)
        target_compile_definitions(${name} PRIVATE ${ARGN})
    endif()
    target_link_libraries(${name} PRIVATE ds2)
endfunction()
add_eyes_mod(vr_eyes_mod)
add_eyes_mod(vr_eyes_refuses VR_EYES_REFUSES)
add_executable(vr_eyes_test vr_eyes_test.cpp)
target_include_directories(vr_eyes_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(vr_eyes_test PRIVATE render)
foreach(case eyes swaps faults process_exit)
    add_test(NAME live_vr_${case} COMMAND vr_eyes_test $<TARGET_FILE:fake_game> $<TARGET_FILE:vr_eyes_mod>
             $<TARGET_FILE:vr_eyes_refuses> ${case})
    test_build(live_vr_${case} sim vr_eyes_test fake_game fake_game_host vr_eyes_mod vr_eyes_refuses)
    set_tests_properties(live_vr_${case} PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
    # Without a graphics card the simulator gives up reading a big picture after two seconds, and these need none.
    set_property(TEST live_vr_${case} APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")
endforeach()
set_tests_properties(live_vr PROPERTIES SKIP_RETURN_CODE 77)
# They time the game's thread and the versions that follow each other: keep other GPU work off their timeline. With AddressSanitizer
# they look for faults in memory, with longer limits (kPatience in vr_eyes_bench.h), and run beside the others.
function(timed_alone)
    if(NOT DS2VR_ASAN)
        set_tests_properties(${ARGN} PROPERTIES RUN_SERIAL TRUE)
    endif()
endfunction()
timed_alone(live_vr_eyes live_vr_swaps live_vr_process_exit)
# Repeated VR shutdowns use the same three-second deadline in both configurations.
# Keep other simulator sessions off the GPU while testing that deadline.
set_tests_properties(live_vr_faults PROPERTIES RUN_SERIAL TRUE)
set_tests_properties(live_vr_swaps PROPERTIES TIMEOUT 400)

# The frame-generation layer's module by its name alone, for the case that brings it into the stand-in before VR starts.
add_library(frame_bridge_layer SHARED frame_bridge_layer.cpp)
set_target_properties(frame_bridge_layer PROPERTIES OUTPUT_NAME XR_APILAYER_XRFrameBridge_diagnostic
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/layer")
# Whole sequences of menus, loads and pictures that stop. Each ends with both eyes shown.
add_executable(vr_return_test vr_return_test.cpp)
target_include_directories(vr_return_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(vr_return_test PRIVATE render)
foreach(case menus room diagnosis first_pair first_retry stops layer own_scene choice_window choice_around credits fps_plain fps_native fps_external)
    add_test(NAME live_vr_return_${case} COMMAND vr_return_test $<TARGET_FILE:fake_game> $<TARGET_FILE:vr_eyes_mod> ${case}
             $<TARGET_FILE:frame_bridge_layer>)
    test_build(live_vr_return_${case} sim vr_return_test fake_game fake_game_host vr_eyes_mod frame_bridge_layer)
    set_tests_properties(live_vr_return_${case} PROPERTIES TIMEOUT 100 SKIP_RETURN_CODE 77)
    set_property(TEST live_vr_return_${case} APPEND PROPERTY ENVIRONMENT
                 "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")
endforeach()
# The two failed camera paths with the player's default queue, apart from the existing plain test.
set_property(TEST live_vr_return_own_scene APPEND PROPERTY ENVIRONMENT "DS2VR_OWN_FRAMES=1")
set_property(TEST live_vr_return_room APPEND PROPERTY ENVIRONMENT "DS2VR_OWN_FRAMES=1")
set_property(TEST live_vr_return_choice_around APPEND PROPERTY ENVIRONMENT "DS2VR_OWN_FRAMES=1")
set_property(TEST live_vr_return_fps_native APPEND PROPERTY ENVIRONMENT "DS2VR_OWN_FRAMES=1")
# Returning to first person checks a wall-clock deadline from the first camera sample.
timed_alone(live_vr_return_own_scene live_vr_return_menus live_vr_return_stops live_vr_return_layer)
# The mod's own frames between two pairs.
add_executable(vr_own_test vr_own_test.cpp)
target_include_directories(vr_own_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(vr_own_test PRIVATE render)
add_test(NAME live_vr_own COMMAND vr_own_test $<TARGET_FILE:fake_game> $<TARGET_FILE:vr_eyes_mod>)
test_build(live_vr_own sim vr_own_test fake_game fake_game_host vr_eyes_mod)
set_tests_properties(live_vr_own PROPERTIES TIMEOUT 100 SKIP_RETURN_CODE 77)
timed_alone(live_vr_own)
set_property(TEST live_vr_own APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")
add_test(NAME live_vr_layer COMMAND vr_eyes_test $<TARGET_FILE:fake_game> $<TARGET_FILE:vr_eyes_mod>
         $<TARGET_FILE:vr_eyes_refuses> layer $<TARGET_FILE:frame_bridge_layer>)
test_build(live_vr_layer sim vr_eyes_test fake_game fake_game_host vr_eyes_mod vr_eyes_refuses frame_bridge_layer)
set_tests_properties(live_vr_layer PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
timed_alone(live_vr_layer)
set_property(TEST live_vr_layer APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(camera_window_tests camera_window_tests.cpp)
target_link_libraries(camera_window_tests PRIVATE camera_window_png)
add_test(NAME live_camera_window COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/camera_window_test.py
    $<TARGET_FILE:camera_window> $<TARGET_FILE:camera_window_tests>)
test_build(live_camera_window unit camera_window camera_window_tests)
set_tests_properties(live_camera_window PROPERTIES TIMEOUT 30)

add_test(NAME live_first COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/first_test.py
    $<TARGET_FILE:fake_game> $<TARGET_FILE:mod_dll>)
test_build(live_first sim fake_game fake_game_host mod_dll)
# Start the longest case early so other tests can run during its waits.
set_tests_properties(live_first PROPERTIES TIMEOUT 70 COST 100)

add_test(NAME live_queue COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/queue_test.py
    $<TARGET_FILE:fake_game> ${mods})
test_build(live_queue sim fake_game fake_game_host lab_mod_magenta lab_mod_cyan)
set_tests_properties(live_queue PROPERTIES TIMEOUT 90)

# `game try`, from the first word to the JSON line, against the stand-in with the real mod.
add_test(NAME live_try COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/try_test.py
    $<TARGET_FILE:fake_game> $<TARGET_FILE:mod_dll>)
test_build(live_try sim fake_game fake_game_host mod_dll)
set_tests_properties(live_try PROPERTIES TIMEOUT 240)
timed_alone(live_try)
set_property(TEST live_try APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")

add_test(NAME live_owner COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/owner_test.py
    $<TARGET_FILE:fake_game> $<TARGET_FILE:mod_dll>)
test_build(live_owner sim fake_game fake_game_host mod_dll)
set_tests_properties(live_owner PROPERTIES TIMEOUT 240 COST 100)

# The game's own sound goes quiet, and nothing else does. Without an audio device the case is skipped.
add_executable(quiet_test quiet_test.cpp)
target_link_libraries(quiet_test PRIVATE loader_live)
add_test(NAME live_quiet COMMAND quiet_test)
test_build(live_quiet unit quiet_test)
set_tests_properties(live_quiet PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

# A game in the background goes on reading its controller: its window is never told that it lost the front.
add_executable(quiet_window_test quiet_window_test.cpp)
target_link_libraries(quiet_window_test PRIVATE loader_live)
add_test(NAME live_quiet_window COMMAND quiet_window_test)
test_build(live_quiet_window unit quiet_window_test)
set_tests_properties(live_quiet_window PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

# Without a graphics card, Windows draws in software and the simulator gives up reading a picture after two seconds.
# These cases check content, order and timing, not resolution, so a small headset is enough.
set_property(TEST live_present_sbs live_queue live_vr APPEND PROPERTY
    ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")

# The player's own version.dll in the same game: the mod is inside, and starts.
set(player_game ${CMAKE_CURRENT_BINARY_DIR}/player)
add_known_proxy(fake_player ${player_game} fake_game fake_game.exe loader_core ds2 player_start)
for_players(fake_player)
add_custom_command(OUTPUT ${player_game}/fake_game.exe ${player_game}/steam_api64.dll
    COMMAND ${CMAKE_COMMAND} -E make_directory ${player_game}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:fake_game> $<TARGET_FILE:fake_steam>
            ${player_game}
    DEPENDS fake_game fake_steam VERBATIM)
add_custom_target(player_game_files ALL DEPENDS ${player_game}/fake_game.exe ${player_game}/steam_api64.dll)
add_test(NAME live_player_runs COMMAND game_test ${player_game}/fake_game.exe)
test_build(live_player_runs sim game_test player_game_files fake_player)
set_tests_properties(live_player_runs PROPERTIES TIMEOUT 40)
# Nobody asks it for anything: VR on by itself, the guide once, and a word to the player when the game is another version.
add_executable(player_vr_test player_vr_test.cpp)
target_include_directories(player_vr_test PRIVATE ${PROJECT_SOURCE_DIR}/lab)
target_link_libraries(player_vr_test PRIVATE render)
add_test(NAME live_player_vr COMMAND player_vr_test ${player_game}/fake_game.exe)
test_build(live_player_vr sim player_vr_test player_game_files fake_player)
set_tests_properties(live_player_vr PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
set_property(TEST live_player_vr APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")
# The tool that opens the real game with that DLL, rehearsed: the first start and the second one of the same player.
add_test(NAME live_player_open COMMAND ${Python3_EXECUTABLE} -E ${CMAKE_CURRENT_SOURCE_DIR}/player_open_test.py ${player_game}/fake_game.exe)
test_build(live_player_open sim player_game_files fake_player)
set_tests_properties(live_player_open PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE)
set_property(TEST live_player_open APPEND PROPERTY ENVIRONMENT "XRSIM_HEADSET_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/small_headset.json")
add_executable(player_input_test player_input_test.cpp)
target_link_libraries(player_input_test PRIVATE player_controls loader_core runtimeobject)
add_test(NAME live_player_input COMMAND player_input_test $<TARGET_FILE:pad_xinput_fixture>)
add_test(NAME live_player_input_compatibility COMMAND player_input_test $<TARGET_FILE:pad_xinput_fixture> --compatibility)
test_build(live_player_input unit player_input_test pad_xinput_fixture)
test_build(live_player_input_compatibility unit player_input_test pad_xinput_fixture)
set_tests_properties(live_player_input live_player_input_compatibility PROPERTIES TIMEOUT 15)
add_executable(player_tests player_tests.cpp)
add_test(NAME live_player_has_no_tools COMMAND player_tests $<TARGET_FILE:player_dll> $<TARGET_FILE:loader_dll>)
test_build(live_player_has_no_tools unit player_tests player_dll loader_dll)
