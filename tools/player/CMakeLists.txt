# Standalone Windows launcher. The user needs only this EXE or the DLL in the Manual folder.
enable_language(RC)
include("${PROJECT_SOURCE_DIR}/cmake/game_record.cmake")
file(READ "${PROJECT_SOURCE_DIR}/game.toml" record)
ds2vr_toml_value(app "${record}" steam_app "[game]")
ds2vr_toml_value(folder "${record}" install_folder "[game]")
ds2vr_toml_value(save "${record}" save_dir "[game]")
string(REGEX REPLACE "^~/Documents/" "" save "${save}")
ds2vr_toml_value(proxy "${record}" loader "[mod]")
configure_file(names.h.in names.h @ONLY)

set(page "${PROJECT_SOURCE_DIR}/tools/launcher")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(icon "${CMAKE_CURRENT_BINARY_DIR}/visor.ico")
add_custom_command(OUTPUT "${icon}" COMMAND "${Python3_EXECUTABLE}" -I -S "${CMAKE_CURRENT_SOURCE_DIR}/icon.py" "${icon}"
                   DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/icon.py" VERBATIM)
add_custom_target(player_icon DEPENDS "${icon}")
set(assets "${CMAKE_CURRENT_BINARY_DIR}/assets.rc")
# Include the shared header only. Development controls and actions are never distributed.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${page}/page.html")
file(READ "${page}/page.html" html)
string(FIND "${html}" "<div class=\"meters dev\"" end)
if(end LESS 0)
    message(FATAL_ERROR "The launcher masthead has moved")
endif()
string(SUBSTRING "${html}" 0 ${end} header)
set(masthead "${CMAKE_CURRENT_BINARY_DIR}/header.html")
file(CONFIGURE OUTPUT "${masthead}" CONTENT "${header}" @ONLY)
# Reference the exact DLL that goes into the same zip. Link after that DLL and rebuild the resource when it changes.
set(player "${CMAKE_BINARY_DIR}/player/version.dll")
configure_file(assets.rc.in "${assets}" @ONLY)
set_source_files_properties("${assets}" PROPERTIES OBJECT_DEPENDS
    "${icon};${player};${masthead};${page}/page.html;${page}/page.css;${CMAKE_CURRENT_SOURCE_DIR}/player.html;${CMAKE_CURRENT_SOURCE_DIR}/player.css;${CMAKE_CURRENT_SOURCE_DIR}/player.js;${barlow_dir}/BarlowCondensed-Light.ttf;${barlow_dir}/BarlowCondensed-Regular.ttf;${barlow_dir}/BarlowCondensed-Medium.ttf")

add_library(player_files STATIC files.cpp bridge.cpp)
target_include_directories(player_files PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(player_files PUBLIC player_support)
add_library(player_actions STATIC launcher.cpp page.cpp server.cpp "${PROJECT_SOURCE_DIR}/src/ds2/panel_copy.cpp")
target_link_libraries(player_actions PUBLIC player_files ws2_32 bcrypt)
add_executable(player_launcher WIN32 main.cpp system.cpp "${assets}")
# rc.exe does not take MSVC's command-line options.
get_directory_property(options COMPILE_OPTIONS)
set_property(TARGET player_launcher PROPERTY COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:CXX>:${options}>")
add_dependencies(player_launcher player_dll player_icon)
if(MSVC)
    target_link_options(player_launcher PRIVATE "/PDBALTPATH:%_PDB%")
endif()
target_link_libraries(player_launcher PRIVATE player_actions dxgi ole32 shell32 uuid user32 advapi32 version)
set_target_properties(player_launcher PROPERTIES OUTPUT_NAME "DS2 VR Player" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/launcher")

# Link the exact UI and actions to stand-ins for Steam, hardware discovery and all user directories.
add_executable(player_actions_tests "${PROJECT_SOURCE_DIR}/tests/loader/player_actions_tests.cpp" "${assets}")
set_property(TARGET player_actions_tests PROPERTY COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:CXX>:${options}>")
target_link_libraries(player_actions_tests PRIVATE player_actions)
add_dependencies(player_actions_tests player_launcher)
add_test(NAME loader_player_actions COMMAND player_actions_tests)
test_build(loader_player_actions unit player_actions_tests)

add_test(NAME loader_player_server COMMAND ${Python3_EXECUTABLE} -I -S "${PROJECT_SOURCE_DIR}/tests/loader/player_server_test.py"
    $<TARGET_FILE:player_actions_tests> $<TARGET_FILE:player_launcher> "${player}")
set_tests_properties(loader_player_server PROPERTIES TIMEOUT 45)
test_build(loader_player_server unit player_actions_tests)

# Launch the packaged binaries without Python on PATH. The instrumented build alone needs MSVC's ASan runtime.
set_tests_properties(loader_player_actions loader_player_server PROPERTIES ENVIRONMENT "PATH=$ENV{SystemRoot}/System32")
if(DS2VR_ASAN)
    get_filename_component(asan_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    cmake_path(NATIVE_PATH asan_bin asan_bin)
    set_tests_properties(loader_player_actions loader_player_server PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_append:${asan_bin}")
endif()
