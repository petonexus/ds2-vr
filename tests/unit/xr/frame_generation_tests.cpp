#include "xr/frame_generation.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

}  // namespace

// The block of OFXR's provider_api.hpp, written here by its places so that a moved field cannot pass.
int FakeGuides(void* block) {
    auto* half = static_cast<std::uint32_t*>(block);
    if (half[0] != 160 || half[1] != 2) return 0;
    auto* field = static_cast<std::uint64_t*>(block) + 1;
    for (std::uint64_t i = 0; i < 14; ++i) field[i] = 100 + i;
    half[30] = 6;
    return 1;
}

int main() {
    const auto guides = xr::GuideReport(&FakeGuides);
    for (const char* expected : {R"("status": "used")", R"("used": 112)", R"("published": 100)", R"("with_depth": 101)",
                                 R"("matched": 109)", R"("not_consecutive": 110)", R"("missing_eye": 106)", R"("stale": 107)"})
        Require(guides.find(expected) != guides.npos, expected);
    Require(xr::GuideReport(nullptr) == "null" && xr::GuideReport([](void*) { return 0; }) == "null" && xr::GuideReport() == "null",
            "nothing is said of the vectors without the layer");
    const xr::LastImage plane{33, 1, true}, pair{33, 1, false};
    Require(plane.Same(33, 1, true), "a stationary screen can use its released image again");
    Require(!plane.Same(34, 1, true) && !plane.Same(33, 0.95f, true), "a new picture or a fade needs a draw");
    Require(!plane.Same(33, 1, false) && !pair.Same(33, 1, true), "no reuse across the flat and stereo boundary");
    Require(pair.Same(33, 1, false) && !xr::LastImage{}.Same(0, 0, false), "a real stereo picture can repeat");
    Require(xr::IsFrameGenerationLayer("XR_APILAYER_OFXR_bridge"), "the OFXR layer by its layer name");
    Require(xr::IsFrameGenerationLayer("ofxr_bridge.dll"), "the OFXR layer by its module name");
    Require(xr::IsFrameGenerationLayer("OFXR"), "the name in upper case");
    Require(!xr::IsFrameGenerationLayer("XR_APILAYER_OFXR_foveated.dll"), "the separate foveation layer cannot generate frames");
    Require(!xr::IsFrameGenerationLayer("ofxr_amd_fidelityfx_framegeneration_dx12.dll"), "a helper DLL is not an OpenXR layer");
    Require(!xr::IsFrameGenerationLayer("OFXR_vulkan_queue_layer.dll"), "a Vulkan helper cannot pace a D3D12 session");
    Require(xr::IsFrameGenerationLayer("OfXr_Bridge.DLL"), "the name in mixed case");
    Require(xr::IsFrameGenerationLayer("prefix-ofxr-suffix"), "the name inside a longer name");
    Require(xr::IsFrameGenerationLayer("XR_APILAYER_XRFrameBridge_diagnostic.dll"), "the module OFXR-Bridge really ships");
    Require(xr::IsFrameGenerationLayer("C:\\Tools\\OFXR\\ofxr\\XR_APILAYER_XRFrameBridge_diagnostic.dll"), "its full path");
    Require(!xr::IsFrameGenerationLayer("XR_APILAYER_MBUCCHIA_toolkit"), "another API layer is not it");
    Require(!xr::IsFrameGenerationLayer("VirtualDesktop"), "the streaming runtime is not it");
    Require(!xr::IsFrameGenerationLayer(""), "an empty name is not it");
    Require(!xr::IsFrameGenerationLayer("ofx"), "a part of the name is not it");
    Require(!xr::IsFrameGenerationLayer("of_xr"), "the letters split by an underscore are not it");
    Require(!xr::IsFrameGenerationLayer("openxr_loader.dll"), "the OpenXR in a loader's name is not it");

    // Asking of this process needs no instance and answers something either way: here, no such layer is loaded.
    Require(!xr::IsFrameGenerationLayerLoaded(), "no frame-generation layer is loaded in the test");

    // A repeated stereo frame goes only without the layer; a new pair and a flat picture always go.
    Require(xr::SubmitFrame(false, false, false) && xr::SubmitFrame(false, false, true), "a new pair is submitted");
    Require(!xr::SubmitFrame(true, false, true), "a repeated pair is not submitted with the layer");
    Require(xr::SubmitFrame(true, false, false), "a repeated pair is submitted without the layer");
    Require(xr::SubmitFrame(true, true, true) && xr::SubmitFrame(true, true, false) &&
                xr::SubmitFrame(false, true, true) && xr::SubmitFrame(false, true, false),
            "a flat picture is submitted either way");

    const auto named = [](bool bridge, bool foveation) {
        std::string all;
        for (const char* layer : xr::ExplicitLayers(bridge, foveation)) all += std::string(layer) + ' ';
        return all;
    };
    Require(named(false, false).empty() && named(false, true).empty(), "a normal session, or foveation alone, names no layer");
    Require(named(true, false) == "XR_APILAYER_OFXRBridge ", "a fixed session needs the bridge alone");
    Require(named(true, true) == "XR_APILAYER_OFXR_foveated XR_APILAYER_OFXRBridge ", "foveation sits between the mod and the bridge");

    std::cout << "[PASS] The frame-generation layer is named in any case, found only when loaded, and a repeated "
                 "stereo frame is submitted only without it.\n";
    return 0;
}
