cmake_minimum_required(VERSION 3.20)
project(ds2vr_core LANGUAGES CXX)

get_filename_component(DS2VR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(core STATIC
    "${DS2VR_ROOT}/src/core/eyes.cpp"
    "${DS2VR_ROOT}/src/core/fps_meter.cpp"
    "${DS2VR_ROOT}/src/core/hand_grab.cpp"
    "${DS2VR_ROOT}/src/core/hand_smoothing.cpp"
    "${DS2VR_ROOT}/src/core/head_anchor.cpp"
    "${DS2VR_ROOT}/src/core/screen.cpp"
)
target_include_directories(core PUBLIC "${DS2VR_ROOT}/src")
target_compile_features(core PUBLIC cxx_std_20)

include(CTest)
if(BUILD_TESTING)
    # Keep assertions active in the library and tests without conflicting /D and /U flags.
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO MINSIZEREL)
        string(REGEX REPLACE "(^| )[/-]DNDEBUG( |$)" " " CMAKE_CXX_FLAGS_${config} "${CMAKE_CXX_FLAGS_${config}}")
    endforeach()

    foreach(suite IN ITEMS core projection head_anchor snap_turn hand_smoothing hand_grab fps_meter screen)
        add_executable(${suite}_tests "${DS2VR_ROOT}/tests/unit/core/${suite}_tests.cpp")
        target_link_libraries(${suite}_tests PRIVATE core)
        add_test(NAME ${suite} COMMAND ${suite}_tests)
    endforeach()
endif()
