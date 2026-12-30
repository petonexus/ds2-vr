cmake_minimum_required(VERSION 3.28)
project(ds2vr LANGUAGES C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "DS2.exe is 64-bit. Build from an x64 toolchain; tools/vrdev.py picks one.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Finds memory errors the tests would otherwise survive. Only for the test build, never for what players run.
# Set before the dependencies: the linker refuses to mix code built with and without it.
option(DS2VR_ASAN "Build with AddressSanitizer" OFF)
if(DS2VR_ASAN)
    add_compile_options(/fsanitize=address)
    add_link_options(/INCREMENTAL:NO)
else()
    # The C++ runtime goes inside: the game must not wait for a redistributable to start. AddressSanitizer wants a single
    # runtime in the process instead.
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
endif()

# Keep debug data in each object so it can be reused independently. The linker still writes the final PDB.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
# The debug data names our files from the checkout on (src\core\pose.h): an object may come from another checkout through the
# compiler cache, and a stack must not send its reader there. tools/machine.py tells the cache that this path does not count.
cmake_path(NATIVE_PATH CMAKE_SOURCE_DIR checkout)
add_compile_options("/d1trimfile:${checkout}\\")
include(cmake/dependencies.cmake)

# Our own code only, from here on.
# With incremental linking a changed archive member can stay stale in a
# re-linked dev executable (also in a hot-reloaded DLL). Compile only the
# objects that changed, then link the current objects as ASan already does.
if(MSVC AND NOT DS2VR_ASAN)
    add_link_options(/INCREMENTAL:NO)
endif()
add_compile_options(/W4 /WX /permissive- /utf-8 /DWIN32_LEAN_AND_MEAN)
add_compile_definitions(NOMINMAX)

# One library per layer, made of every .cpp in its folder: a new file needs no edit here. A layer links only the ones it
# may include (docs/ARCHITECTURE.md).
function(layer name)
    file(GLOB sources CONFIGURE_DEPENDS src/${name}/*.cpp)
    add_library(${name} STATIC ${sources})
    target_include_directories(${name} PUBLIC src)
    target_link_libraries(${name} PUBLIC ${ARGN})
endfunction()

layer(core)
include(cmake/controls.cmake)  # the Controls tab, made from docs/LIVE.md
layer(xr core OpenXR::openxr_loader d3d12 dxgi)
set_source_files_properties(src/xr/motion_file.cpp src/xr/end_watch.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)  # players do not link it
layer(render xr windowscodecs ole32 imgui d3d11 dcomp)
target_include_directories(render PRIVATE "${shader_dir}")
shader(render StereoVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sbs_blit.hlsl" Triangle vs /Ges)
shader(render StereoPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sbs_blit.hlsl" ReadEye ps /Ges)
shader(render StereoDetailPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sbs_blit.hlsl" ReadSrgbDetail ps /Ges)
shader(render BackdropPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/backdrop.hlsl" Extend ps /Ges)
add_custom_command(OUTPUT "${shader_dir}/BackdropPS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sbs_blit.hlsl")
shader(render MagazineVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/magazine.hlsl" Shape vs /Ges)
shader(render MagazinePS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/magazine.hlsl" Finish ps /Ges)
shader(render RegionVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/region_blit.hlsl" Triangle vs /Ges)
shader(render RegionPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/region_blit.hlsl" Draw ps /Ges)
shader(render RecordVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/record.hlsl" Fill vs /Ges)
shader(render RecordPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/record.hlsl" Show ps /Ges)
shader(render SkyCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/sky_motion.hlsl" main cs /O3)
shader(render TrailCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/trail_clean.hlsl" main cs /O3)
shader(render WarpVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" vs vs /O3)
shader(render WarpMotionPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_motion.hlsl" field ps /O3)
shader(render WarpBlendPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_blend.hlsl" iwarp ps /O3)
shader(render WarpBlendToldPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_blend.hlsl" iwarpq ps /O3)
shader(render WarpBlendCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_blend.hlsl" iwarpcs cs /O3)
shader(render WarpMotionCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_motion.hlsl" fieldcs cs /O3)
shader(render WarpDetailCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_detail.hlsl" idetailcs cs /O3)
shader(render WarpClearCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" iclear cs /O3)
shader(render WarpCurveCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" icurve cs /O3)
shader(render WarpMarkCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" imark cs /O3)
shader(render WarpSplatCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" isplat cs /O3)
shader(render WarpFlowCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_flow.hlsl" iflow cs /O3)
shader(render WarpSplatBeforeCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" isplatp cs /O3)
shader(render WarpPlanCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" iplan cs /O3)
shader(render WarpLightCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" ilight cs /O3)
shader(render WarpLightTellCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl" ilightq cs /O3)
shader(render WarpDetailPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_detail.hlsl" idetail ps /O3)
shader(render WarpDetailToldPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_detail.hlsl" idetailq ps /O3)
foreach(blend PS ToldPS CS)
    add_custom_command(OUTPUT "${shader_dir}/WarpBlend${blend}.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl")
endforeach()
add_custom_command(OUTPUT "${shader_dir}/WarpDetailCS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl")
add_custom_command(OUTPUT "${shader_dir}/WarpFlowCS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl")
add_custom_command(OUTPUT "${shader_dir}/WarpDetailPS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl")
add_custom_command(OUTPUT "${shader_dir}/WarpDetailToldPS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/frame_warp.hlsl")
foreach(pass VS MotionPS BlendPS BlendToldPS ClearCS CurveCS MarkCS SplatCS FlowCS SplatBeforeCS PlanCS LightCS LightTellCS DetailPS DetailToldPS BlendCS MotionCS DetailCS)
    add_custom_command(OUTPUT "${shader_dir}/Warp${pass}.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_views.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/src/render/warp_hands.hlsl")
endforeach()
foreach(pass Step Wipe BackA BackB Follow NearA NearB Spread SplatA SplatB Cracks Fold Holes Compose Sides Paint Lead Lend)
    shader(render Build${pass}CS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_build.hlsl" ${pass} cs /O3)
    add_custom_command(OUTPUT "${shader_dir}/Build${pass}CS.h" APPEND DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_lights.hlsl")
endforeach()
shader(render DenseVS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" vs vs /O3)
shader(render DenseDifferencePS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" difference ps /O3)
shader(render DenseQuietPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" quiet ps /O3)
shader(render DenseDifferenceCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" differencecs cs /O3)
shader(render DenseQuietCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" quietcs cs /O3)
shader(render DenseFinishPS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/dense_eyes.hlsl" finish ps /O3)
shader(render StopsGainCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_stops.hlsl" gain cs /O3)
shader(render StopsQuietCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_stops.hlsl" quiet cs /O3)
shader(render StopsShrinkCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_stops.hlsl" shrink cs /O3)
shader(render StopsGainThreeCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_stops.hlsl" gainthree cs /O3)
shader(render StopsShrinkThreeCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/eye_stops.hlsl" shrinkthree cs /O3)
shader(render MiddlePlantsCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/middle_plants.hlsl" plants cs /O3)
shader(render MiddleGroundCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/middle_tall.hlsl" ground cs /O3)
shader(render MiddleTallCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/middle_tall.hlsl" tall cs /O3)
shader(render PartMotionCS "${CMAKE_CURRENT_SOURCE_DIR}/src/render/part_motion.hlsl" main cs /O3)
target_sources(render PRIVATE "${panel_fonts_cpp}")
layer(decima core)
layer(ds2 decima render userenv)

# The scene that stands in for the game's world. Tests and the programs in lab/ use it; players never get it.
add_library(lab_scene STATIC lab/scene.cpp lab/room.cpp lab/body.cpp)
target_include_directories(lab_scene PUBLIC lab)
target_link_libraries(lab_scene PUBLIC xr d3dcompiler)

enable_testing()

# CTest chooses the cases. Ninja knows the complete build for each one, even before the executable exists.
function(test_build name level)
    add_custom_target(for_test_${name})
    add_dependencies(for_test_${name} ${ARGN})
    set_tests_properties(${name} PROPERTIES LABELS ${level})
    if(level STREQUAL "sim")
        set_tests_properties(${name} PROPERTIES TIMEOUT 120 PROCESSORS 2
            ENVIRONMENT "XRSIM_DIR=${CMAKE_BINARY_DIR}/simulator/${name}")
    endif()
endfunction()

include(cmake/replays.cmake)

# tests/unit/<layer>/<name>_tests.cpp links that layer and what it links, nothing more.
foreach(tested core xr render decima ds2)
    file(GLOB sources CONFIGURE_DEPENDS tests/unit/${tested}/*_tests.cpp)
    foreach(source ${sources})
        cmake_path(GET source STEM name)
        if(name STREQUAL "recorded_punches_tests" AND NOT DS2VR_REPLAY_DIR)
            continue()
        endif()
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE ${tested})
        string(REGEX REPLACE "_tests$" "" test ${name})
        add_test(NAME ${test} COMMAND ${name})
        test_build(${test} unit ${name})
        ds2vr_replays(${name} ${tested} ${test})
    endforeach()
endforeach()

# The two threads in turns must get CPU time before their deadline. Wall time in hook_time
# includes preemption too. Keep both away from the software renderer and the other preset.
set_tests_properties(turns hook_time PROPERTIES RUN_SERIAL TRUE)
# Concurrent WARP jobs have lost the software device while reading back the rotating hand.
# Run the same draws and comparisons alone in each preset.
set_tests_properties(warp_hands PROPERTIES RUN_SERIAL TRUE)

every_shader()
target_include_directories(shader_reads_tests PRIVATE "${shader_dir}")  # it reads the compiled shaders
target_compile_definitions(rehearsal_layout_tests PRIVATE DS2VR_REHEARSALS="${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher/rehearsals")

# tests/sim/<name>_test.cpp needs the simulator; tools/vrdev.py starts them with the right variables, each in its folder.
file(GLOB sources CONFIGURE_DEPENDS tests/sim/*_test.cpp)
foreach(source ${sources})
    cmake_path(GET source STEM name)
    string(REGEX REPLACE "_test$" "" test ${name})
    add_executable(${test}_sim_test ${source})
    target_link_libraries(${test}_sim_test PRIVATE render lab_scene)
    add_test(NAME ${test} COMMAND ${test}_sim_test)
    test_build(${test} sim ${test}_sim_test)
endforeach()

add_executable(lab lab/main.cpp)
target_link_libraries(lab PRIVATE render lab_scene)

# A one-image lab tool. Neither target is linked into the mod.
add_library(camera_window_png STATIC lab/camera_window_png.cpp)
target_include_directories(camera_window_png PUBLIC lab)
target_link_libraries(camera_window_png PUBLIC d3d11 windowscodecs ole32)

add_executable(camera_window lab/camera_window.cpp)
target_link_libraries(camera_window PRIVATE camera_window_png dwmapi runtimeobject user32)

# The proxy the game loads (version.dll), and the programs that prove it without the game.
add_subdirectory(src/loader)
add_subdirectory(tests/loader)
add_subdirectory(tools/player)

# The program that stands in for the game, and the proof that the mod's code changes while it runs.
add_subdirectory(tests/live)

# Batch sources with expensive shared includes. Keep each test and the hot-reloaded DLL separate.
# An explicit -DCMAKE_UNITY_BUILD=OFF still allows a check of every translation unit on its own.
if(NOT DEFINED CMAKE_UNITY_BUILD)
    set_target_properties(openxr_loader xr loader_core loader_live PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 5
        UNITY_BUILD_RELOCATABLE ON)  # the same batches in every checkout, for the shared compiler cache
endif()

add_subdirectory(lab/judge)
add_subdirectory(lab/dlss_queues)
