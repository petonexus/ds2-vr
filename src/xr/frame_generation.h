// The OFXR frame-generation API layer, when it is loaded in this process.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace xr {

struct LastImage {
    std::uint64_t id = 0;
    float light = 0;
    bool flat = false;
    bool Same(std::uint64_t next, float brightness, bool screen) const {
        return id && next == id && brightness == light && flat == screen;
    }
};

// Match the layer's own file name, excluding OFXR's separate foveation and graphics helpers.
bool IsFrameGenerationLayer(std::string_view name);

// Whether such a layer is loaded in this process. Asked after the OpenXR instance is created, when the loader has
// brought the layer's module in.
bool IsFrameGenerationLayerLoaded();

// The layers of a private OFXR session, in the order the instance asks for them: foveation nearest the mod, so it counts the
// mod's own frames and not the ones made up. It takes its settings from the bridge, so alone it is nothing.
std::span<const char* const> ExplicitLayers(bool bridge, bool foveation);

// What OFXR-Bridge says of the motion vectors that the game gives DLSS: how many of its made-up frames used them, and why not
// if none did. It counts only while its profile asks for them (Hybrid). JSON, or "null" without the layer. `read` is the
// function the layer exports for this, OFXR_GetDlssGuideStatisticsV2: 1 when it has filled the block it is given.
using ReadGuides = int (*)(void*);
std::string GuideReport(ReadGuides read);
std::string GuideReport();

// Whether a frame may be submitted. `again` means no new pair since the image drawn last. With the frame-generation
// layer active, a repeated stereo frame is not submitted: the layer counts every submission as a real frame of the
// game and makes up the ones in between, so showing the last image again would spoil it. A flat picture is always
// submitted, and without the layer nothing changes.
bool SubmitFrame(bool again, bool flat, bool frame_generation);

}  // namespace xr
