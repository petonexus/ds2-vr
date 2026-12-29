# The official OpenXR loader, inside our own files: nothing extra to install next to the game.
set(DS2VR_DEPS_DIR "${CMAKE_BINARY_DIR}/deps" CACHE PATH "Where downloaded dependencies live; builds may share it")
set(openxr_dir "${DS2VR_DEPS_DIR}/openxr-sdk-1.1.65")
if(EXISTS "${openxr_dir}/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_OPENXR "${openxr_dir}")
endif()
set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE)
include(FetchContent)
FetchContent_Declare(openxr
    URL https://github.com/KhronosGroup/OpenXR-SDK/archive/refs/tags/release-1.1.65.tar.gz
    URL_HASH SHA256=27aa797baf680c5f836b6138e78e59e2f72d6becfef6d4587ed9a57756d6d3b3
    SOURCE_DIR "${openxr_dir}"
    EXCLUDE_FROM_ALL SYSTEM)
FetchContent_MakeAvailable(openxr)
if(NOT DS2VR_ASAN)
    set_target_properties(openxr_loader PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreaded)  # it sets its own
endif()

# Changes the first bytes of a function of the game so that it calls us first. The release with its disassembler.
set(safetyhook_dir "${DS2VR_DEPS_DIR}/safetyhook-0.7.0")
if(EXISTS "${safetyhook_dir}/safetyhook.cpp")
    set(FETCHCONTENT_SOURCE_DIR_SAFETYHOOK "${safetyhook_dir}")
endif()
FetchContent_Declare(safetyhook
    URL https://github.com/cursey/safetyhook/releases/download/v0.7.0/safetyhook-amalgamated-zydis.zip
    URL_HASH SHA256=505d4c07ec1c5b94a17f3906ca86afbe1264e738d8becaa244866694c6200c2c
    SOURCE_DIR "${safetyhook_dir}")
FetchContent_MakeAvailable(safetyhook)
add_library(safetyhook STATIC "${safetyhook_dir}/safetyhook.cpp" "${safetyhook_dir}/Zydis.c")
target_include_directories(safetyhook SYSTEM PUBLIC "${safetyhook_dir}")
target_compile_definitions(safetyhook PUBLIC ZYDIS_STATIC_BUILD ZYCORE_STATIC_BUILD)
set_target_properties(safetyhook PROPERTIES CXX_STANDARD 23)
target_compile_options(safetyhook PRIVATE /wd4005)  # it defines NOMINMAX again

# Dear ImGui draws the mod's panel in the headset: its core, and its Direct3D 12 renderer.
set(imgui_dir "${DS2VR_DEPS_DIR}/imgui-1.93.1")
if(EXISTS "${imgui_dir}/imgui.cpp")
    set(FETCHCONTENT_SOURCE_DIR_IMGUI "${imgui_dir}")
endif()
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
    URL_HASH SHA256=ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af
    SOURCE_DIR "${imgui_dir}")
FetchContent_MakeAvailable(imgui)
include("${CMAKE_CURRENT_LIST_DIR}/shaders.cmake")
add_library(imgui STATIC "${imgui_dir}/imgui.cpp" "${imgui_dir}/imgui_draw.cpp" "${imgui_dir}/imgui_tables.cpp"
    "${imgui_dir}/imgui_widgets.cpp" "${shader_dir}/imgui_impl_dx12.cpp")
shader(imgui PanelVS "${shader_dir}/PanelVS.hlsl" main vs)
shader(imgui PanelPS "${shader_dir}/PanelPS.hlsl" main ps)
target_include_directories(imgui SYSTEM PUBLIC "${imgui_dir}" "${imgui_dir}/backends")
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_WIN32_FUNCTIONS)
target_link_libraries(imgui PUBLIC d3d12 dxgi d3dcompiler)

# The panel's type, Barlow Condensed (SIL Open Font License 1.1), built into the mod as bytes: nothing to install with it.
set(barlow_commit cffbc424fcb5505f068e47bd9e0ee9c20e0d183b)
set(barlow_dir "${DS2VR_DEPS_DIR}/barlow-condensed-${barlow_commit}")
set(barlow_fonts
    Light 2c37e1e6b5feb71d38a42e6180d2e2f4ca1aad22cfecbd017430f3863deba67d
    Regular 583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996
    Medium 262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17)
set(panel_fonts_cpp "${CMAKE_BINARY_DIR}/generated/panel_fonts.cpp")
set(panel_fonts_text "// Made by cmake/dependencies.cmake from Barlow Condensed at ${barlow_commit}. SIL Open Font License 1.1.\n")
string(APPEND panel_fonts_text "#include \"render/panel_fonts.h\"\n\nnamespace render {\nnamespace {\n")
set(panel_fonts_calls "")
while(barlow_fonts)
    list(POP_FRONT barlow_fonts weight hash)
    set(file "${barlow_dir}/BarlowCondensed-${weight}.ttf")
    if(NOT EXISTS "${file}")
        file(DOWNLOAD "https://raw.githubusercontent.com/google/fonts/${barlow_commit}/ofl/barlowcondensed/BarlowCondensed-${weight}.ttf"
            "${file}" EXPECTED_HASH SHA256=${hash} STATUS status)
    endif()
    file(SHA256 "${file}" found)
    if(NOT found STREQUAL hash)
        message(FATAL_ERROR "BarlowCondensed-${weight}.ttf does not have the expected SHA-256")
    endif()
    file(READ "${file}" bytes HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
    string(APPEND panel_fonts_text "const std::uint8_t k${weight}[] = {${bytes}};\n")
    string(APPEND panel_fonts_calls "std::span<const std::uint8_t> PanelFont${weight}() { return k${weight}; }\n")
endwhile()
string(APPEND panel_fonts_text "}  // namespace\n\n${panel_fonts_calls}\n}  // namespace render\n")
file(CONFIGURE OUTPUT "${panel_fonts_cpp}" CONTENT "${panel_fonts_text}" @ONLY)
