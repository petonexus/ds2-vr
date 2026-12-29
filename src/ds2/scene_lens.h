// How two eyes see a shot that the game shows on the big screen: with the depth of what stands behind a window, and never doll's
// eyes or a giant's. The game's camera, its frame and its place stay as the game chose them.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decima/view_source.h"
#include "ds2/eyes.h"
#include "ds2/scene_stand.h"

namespace ds2 {

struct SceneView {
    static constexpr float kSubject = 2, kNearest = 0.3f, kFarthest = 20;

    float subject = kSubject;  // metres from the camera to what stands in the glass. Farther things lie behind it, nearer ones before it
    float eyes = 0.064f;       // metres between his
    float width = 4.2f;        // metres of the screen in the room
    SceneWay way = SceneWay::Window;
    bool kept = false;  // for as long as a scene lasts, which then says the way and the subject (ds2/scene_show.h)
};

// What a shot is about by the camera's own focus, from where to where it is sharp: the nearest that is sharp. Without one that makes
// sense, kSubject.
float SubjectOf(const std::optional<std::array<float, 2>>& focus);

// Each eye keeps the whole frame of the shot, so that both pictures fit the same screen. They stand apart by his own distance made
// smaller as the frame at the subject is smaller than the screen, and at most by all of it. At the subject the two pictures meet. The
// farthest things then lie as far apart on the screen as his eyes are, which is straight ahead for both.
EyeLens SceneLens(const decima::ViewFrustum& camera, const SceneView& view);

struct SceneRequest {
    std::uint64_t duration_ms = 0;
    float subject = SceneView::kSubject;
    SceneWay way = SceneWay::Window;
    bool kept = false;
};
// "kept", or "MS [around] [METRES]" from 1 ms to `most`. Nothing for a text that is not exactly that, or for a subject outside kNearest
// to kFarthest.
std::optional<SceneRequest> ParseSceneRequest(std::string_view arguments, std::uint64_t most);

}  // namespace ds2
