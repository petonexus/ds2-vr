# The proxy the game loads: version.dll. game.toml is read here, so a new build there is a new build here.
include(${PROJECT_SOURCE_DIR}/cmake/game_record.cmake)
ds2vr_read_game_record(${PROJECT_SOURCE_DIR}/game.toml)
set(GAME_EXE ${GAME_EXE} PARENT_SCOPE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/game.toml)
ds2vr_write_game_header(${CMAKE_BINARY_DIR}/generated/loader/game_record.h)

# The contract between host and mod is the text of live.h: two builds that read a different one refuse each other.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/src/core/live.h)
file(SHA256 ${PROJECT_SOURCE_DIR}/src/core/live.h contract)
string(SUBSTRING ${contract} 0 8 contract)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/live_contract.h CONTENT
"#pragma once\n#include <cstdint>\ninline constexpr std::uint32_t kLiveContract = 0x${contract};  // src/core/live.h\n")

# loader_core: everything but what makes a DLL. loader_live: what only development has, as objects, because its commands
# register themselves and a library would drop them.
file(GLOB sources CONFIGURE_DEPENDS *.cpp)
list(REMOVE_ITEM sources ${CMAKE_CURRENT_SOURCE_DIR}/patch.cpp)
add_library(loader_patch STATIC patch.cpp)
set_target_properties(loader_patch PROPERTIES CXX_STANDARD 23)  # SafetyHook asks for it
target_include_directories(loader_patch PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(loader_patch PRIVATE safetyhook)
# The native player launcher uses these too, without loading the host, hooks or renderer.
set(common identify.cpp log.cpp openxr_runtime.cpp sha256.cpp player_report.cpp player_privacy.cpp player_history.cpp player_measure.cpp)
list(TRANSFORM common PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
list(REMOVE_ITEM sources ${common})
add_library(player_support STATIC ${common})
target_include_directories(player_support PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(player_support PUBLIC core PRIVATE bcrypt advapi32)
add_library(loader_core STATIC ${sources})
target_include_directories(loader_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(loader_core PUBLIC decima player_support PRIVATE bcrypt loader_patch dbghelp advapi32)
# These units keep private state and Windows headers of their own.
set_source_files_properties(faults.cpp player_record.cpp player_history.cpp player_measure.cpp player_walk.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

file(GLOB sources CONFIGURE_DEPENDS live/*.cpp)
add_library(loader_live OBJECT ${sources})
target_include_directories(loader_live PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(loader_live PRIVATE DS2VR_MOD_DLL="${CMAKE_BINARY_DIR}/mod/ds2vr_mod.dll")
target_link_libraries(loader_live PUBLIC loader_core render advapi32 dbghelp ws2_32 ole32)

# All proxies share the Windows exports. Only dllmain.cpp reads the per-host game record.
add_library(proxy_exports OBJECT dll/exports.cpp)
target_include_directories(proxy_exports PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_library(player_controls OBJECT live/pad.cpp live/viewpoint.cpp)
target_include_directories(player_controls PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(player_controls PRIVATE DS2VR_PLAYER)
add_library(player_start OBJECT dll/player.cpp)
target_include_directories(player_start PRIVATE ${PROJECT_SOURCE_DIR}/src)

# A version.dll in `folder`, for the builds of the game listed in `record`/loader/game_record.h.
function(add_proxy name folder record)
    set(here ${PROJECT_SOURCE_DIR}/src/loader/dll)
    add_library(${name} SHARED ${here}/dllmain.cpp ${here}/version.def)
    set_target_properties(${name} PROPERTIES
        OUTPUT_NAME version
        RUNTIME_OUTPUT_DIRECTORY ${folder}
        ARCHIVE_OUTPUT_DIRECTORY ${folder}/implib)  # not next to the DLL: tests link the system's version.lib
    target_include_directories(${name} PRIVATE ${record})
    target_link_libraries(${name} PRIVATE proxy_exports ${ARGN})
endfunction()

# What development installs: the host, which takes the mod from its own DLL and swaps it while the game runs.
add_proxy(loader_dll ${CMAKE_BINARY_DIR}/loader ${CMAKE_BINARY_DIR}/generated loader_live)
target_sources(loader_dll PRIVATE dll/secondary_views.cpp)
target_compile_definitions(loader_dll PRIVATE DS2VR_TRIAL_HOST)
add_library(mod_dll SHARED dll/mod_dll.cpp)
set_target_properties(mod_dll PROPERTIES OUTPUT_NAME ds2vr_mod RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/mod)
target_include_directories(mod_dll PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(mod_dll PRIVATE ds2)
target_link_options(mod_dll PRIVATE /MANIFEST:NO)  # else the linker writes the DLL twice, and the game swaps twice

# What players install: one DLL with the mod inside, and no way to talk to it or to swap it. It looks at the game's file
# itself, before the game's first instruction, and only then prepares both eyes.
function(for_players name)
    target_sources(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src/loader/dll/secondary_views.cpp)
    target_compile_definitions(${name} PRIVATE DS2VR_PLAYER)
    target_link_libraries(${name} PRIVATE player_controls)
endfunction()
add_proxy(player_dll ${CMAKE_BINARY_DIR}/player ${CMAKE_BINARY_DIR}/generated loader_core ds2 player_start)
for_players(player_dll)
if(MSVC)
    # Keep the PDB locally. Ship only its filename in the CodeView record.
    target_link_options(player_dll PRIVATE "/PDBALTPATH:%_PDB%")
endif()
