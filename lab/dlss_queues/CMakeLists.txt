# Does DLSS run beside the drawing? A bench outside the game: the same DLSS on the drawing queue and on a compute queue (#134).
# The mod links none of it. The rehearsal runs in software with a stand-in, so its test needs no graphics card.
add_library(dlss_queues_core STATIC bench.cpp card.cpp numbers.cpp stages.cpp stand_in.cpp)
target_include_directories(dlss_queues_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE "${shader_dir}")
target_link_libraries(dlss_queues_core PUBLIC d3d12 dxgi)
foreach(pass Inputs StandIn Noise)
    shader(dlss_queues_core Queues${pass}CS "${CMAKE_CURRENT_SOURCE_DIR}/queues.hlsl" ${pass} cs /O3)
endforeach()
shader(dlss_queues_core QueuesFullVS "${CMAKE_CURRENT_SOURCE_DIR}/queues.hlsl" Full vs /O3)
shader(dlss_queues_core QueuesSmallVS "${CMAKE_CURRENT_SOURCE_DIR}/queues.hlsl" Small vs /O3)
shader(dlss_queues_core QueuesHeavyPS "${CMAKE_CURRENT_SOURCE_DIR}/queues.hlsl" Heavy ps /O3)

# NVIDIA's DLSS SDK is not part of this repository and is not fetched. Whoever has it names its folder; without it the program
# still builds and can only rehearse.
set(DS2VR_DLSS_SDK "$ENV{DS2VR_DLSS_SDK}" CACHE PATH "Folder of NVIDIA's DLSS SDK, for lab/dlss_queues only")
add_executable(dlss_queues main.cpp)
target_link_libraries(dlss_queues PRIVATE dlss_queues_core advapi32 version)
if(DS2VR_DLSS_SDK)
    target_sources(dlss_queues PRIVATE ngx.cpp)
    target_compile_definitions(dlss_queues PRIVATE DS2VR_WITH_DLSS)
    target_include_directories(dlss_queues SYSTEM PRIVATE "${DS2VR_DLSS_SDK}/include")
    if(DS2VR_ASAN)
        target_link_libraries(dlss_queues PRIVATE "${DS2VR_DLSS_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib")
    else()
        target_link_libraries(dlss_queues PRIVATE "${DS2VR_DLSS_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib")
    endif()
endif()

add_executable(dlss_queues_tests dlss_queues_tests.cpp)
target_link_libraries(dlss_queues_tests PRIVATE dlss_queues_core)
add_test(NAME dlss_queues COMMAND dlss_queues_tests)
test_build(dlss_queues unit dlss_queues_tests dlss_queues)
set_tests_properties(dlss_queues PROPERTIES TIMEOUT 120)
